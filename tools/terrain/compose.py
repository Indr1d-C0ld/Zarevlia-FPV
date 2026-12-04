"""Ricompone le tre zone d'origine (FONTI.md) nel terreno di Zarevlia, 32 × 32 km a passo di 10 m.

Uso: python3 -I compose.py [cartella dati] [cartella uscita]
Uscite: altezze_10m.npy (float32, m), copertura_10m.npy (uint8, classi WorldCover), anteprima.png.

Coordinate della mappa: x verso est, y verso nord, in metri da 0 a 32000; riga 0 = nord.
Schema: base dalla zona A (ruotata e specchiata, rilievo scalato sopra la piana del fiume), fascia del fiume dalla zona B al centro (x 9–25 km),
rilievi minerari della zona C (solo il rilievo locale) a sud-est, deformazione del dominio su tutto."""
import os, sys, zlib, struct
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import geotiff

SIZE = 32000.0
STEP = 10.0
N = int(SIZE / STEP)
SEED = 20261126

DATA = sys.argv[1] if len(sys.argv) > 1 else '/media/randolph/Data/Melchior-dati/terreno'
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(DATA, 'composto')


def bilinear(a, r, c):
    r = np.clip(r, 0, a.shape[0] - 1.001)
    c = np.clip(c, 0, a.shape[1] - 1.001)
    r0, c0 = np.floor(r).astype(int), np.floor(c).astype(int)
    fr, fc = r - r0, c - c0
    return ((a[r0, c0] * (1 - fc) + a[r0, c0 + 1] * fc) * (1 - fr) + (a[r0 + 1, c0] * (1 - fc) + a[r0 + 1, c0 + 1] * fc) * fr)


def nearest(a, r, c):
    return a[np.clip(np.rint(r).astype(int), 0, a.shape[0] - 1), np.clip(np.rint(c).astype(int), 0, a.shape[1] - 1)]


class Source:
    """Riquadro sorgente con trasformazione: (u, v) metri locali → lat/lon attorno a un centro, con rotazione e specchio."""
    def __init__(self, dem, cover, lat, lon, rot_deg=0.0, mirror=False):
        self.dem, self.cover = geotiff.GeoTiff(dem), geotiff.GeoTiff(cover)
        self.lat, self.lon, self.rot, self.mirror = lat, lon, np.radians(rot_deg), mirror
        self.h = self.dem.read().astype(np.float32)
        self.m_lat = 111320.0
        self.m_lon = 111320.0 * np.cos(np.radians(lat))

    def latlon(self, u, v):
        if self.mirror:
            u = -u
        cu, su = np.cos(self.rot), np.sin(self.rot)
        e, n = u * cu - v * su, u * su + v * cu
        return self.lat + n / self.m_lat, self.lon + e / self.m_lon

    def height(self, u, v):
        lat, lon = self.latlon(u, v)
        return bilinear(self.h, (self.dem.lat0 - lat) / self.dem.dlat, (lon - self.dem.lon0) / self.dem.dlon)

    def landcover(self, u, v, block=None):
        lat, lon = self.latlon(u, v)
        r = (self.cover.lat0 - lat) / self.cover.dlat
        c = (lon - self.cover.lon0) / self.cover.dlon
        r0, r1, c0, c1 = int(r.min()) - 2, int(r.max()) + 3, int(c.min()) - 2, int(c.max()) + 3
        w = self.cover.read(r0, c0, r1 - r0, c1 - c0)
        return nearest(w, r - r0, c - c0)


def blur(a, radius_px):
    """Sfocatura approssimativamente gaussiana: tre medie mobili separabili (somme cumulative)."""
    out = a.astype(np.float64)
    k = max(1, int(radius_px))
    for _ in range(3):
        for axis in (0, 1):
            p = np.pad(out, [(k, k) if ax == axis else (0, 0) for ax in (0, 1)], mode='edge')
            c = np.cumsum(p, axis=axis)
            c = np.concatenate([np.zeros_like(np.take(c, [0], axis=axis)), c], axis=axis)
            out = (np.take(c, np.arange(2 * k + 1, c.shape[axis]), axis=axis) - np.take(c, np.arange(0, c.shape[axis] - 2 * k - 1), axis=axis)) / (2 * k + 1)
    return out.astype(np.float32)


def smooth_noise(rng, cells, n):
    """Rumore liscio: griglia casuale cells×cells interpolata in modo bicubico (Catmull–Rom) su n×n."""
    g = rng.standard_normal((cells + 3, cells + 3))
    t = np.linspace(0, cells, n, endpoint=False) + 1
    i = np.floor(t).astype(int)
    f = t - i
    def w(f):
        return np.stack([(-f ** 3 + 2 * f ** 2 - f) / 2, (3 * f ** 3 - 5 * f ** 2 + 2) / 2, (-3 * f ** 3 + 4 * f ** 2 + f) / 2, (f ** 3 - f ** 2) / 2])
    wr, wc = w(f), w(f)
    rows = sum(wr[k][:, None] * g[i - 1 + k] for k in range(4))
    return sum(wc[k][None, :] * rows[:, i - 1 + k] for k in range(4))


A_RELIEF = 0.55        # scala verticale del rilievo della zona A


def smooth_max(a, b, k):
    """Massimo raccordato su una larghezza k (niente spigoli dove a incrocia b)."""
    return 0.5 * (a + b + np.sqrt((a - b) ** 2 + k * k))


def smoothstep(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def components(mask):
    """Etichette delle regioni connesse (vicinato a 8) di una maschera piccola; 0 = fuori."""
    lab = np.zeros(mask.shape, dtype=np.int32)
    n = 0
    for r0, c0 in zip(*np.where(mask)):
        if lab[r0, c0]:
            continue
        n += 1
        lab[r0, c0] = n
        stack = [(r0, c0)]
        while stack:
            r, c = stack.pop()
            for dr in (-1, 0, 1):
                for dc in (-1, 0, 1):
                    rr, cc = r + dr, c + dc
                    if 0 <= rr < mask.shape[0] and 0 <= cc < mask.shape[1] and mask[rr, cc] and not lab[rr, cc]:
                        lab[rr, cc] = n
                        stack.append((rr, cc))
    return lab


def carve_river(h, lc, x, y, pts, level0, level1, bed=120.0, plain=450.0, wall=0.10):
    """Scava un fiume lungo la spezzata pts (metri): alveo, piana leggermente in salita, versanti di valle.
    La quota dell'acqua va da level0 a level1 lungo il percorso."""
    pts = np.asarray(pts, float)
    seg_len = np.hypot(*np.diff(pts, axis=0).T)
    total = seg_len.sum()
    pad = plain + 2500
    box = (x > pts[:, 0].min() - pad) & (x < pts[:, 0].max() + pad) & (y > pts[:, 1].min() - pad) & (y < pts[:, 1].max() + pad)
    rows, cols = np.where(box.any(axis=1))[0], np.where(box.any(axis=0))[0]
    sub = np.ix_(rows, cols)
    X, Y = x[sub], y[sub]
    best = np.full(X.shape, 1e12)
    along = np.zeros(X.shape)
    acc = 0.0
    for (ax, ay), (bx, by), L in zip(pts[:-1], pts[1:], seg_len):
        t = np.clip(((X - ax) * (bx - ax) + (Y - ay) * (by - ay)) / (L * L), 0, 1)
        d = np.hypot(X - (ax + t * (bx - ax)), Y - (ay + t * (by - ay)))
        better = d < best
        best = np.where(better, d, best)
        along = np.where(better, acc + t * L, along)
        acc += L
    level = level0 + (level1 - level0) * along / total
    target = level + np.where(best < plain, 1.5 * best / plain, 1.5 + (best - plain) * wall)
    h[sub] = np.minimum(h[sub], target)
    c = lc[sub]
    c = np.where(best < bed / 2, 80, np.where(best < bed / 2 + 70, 10, np.where((best < plain) & (c == 40), 30, c)))
    lc[sub] = c.astype(lc.dtype)


def write_png(path, rgb):
    """PNG a 8 bit, RGB o RGBA (con il canale alfa)."""
    h, w, ch = rgb.shape
    raw = b''.join(b'\0' + rgb[y].astype(np.uint8).tobytes() for y in range(h))
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6 if ch == 4 else 2, 0, 0, 0)) +
                           chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))


COLORS = {10: (34, 100, 34), 20: (150, 140, 70), 30: (170, 190, 110), 40: (225, 205, 130), 50: (200, 60, 60),
          60: (180, 170, 150), 70: (250, 250, 250), 80: (60, 110, 200), 90: (70, 150, 160), 95: (0, 120, 90), 100: (200, 220, 170)}


def main():
    os.makedirs(OUT, exist_ok=True)
    rng = np.random.default_rng(SEED)
    D = DATA
    A = Source(f'{D}/dem/Copernicus_DSM_COG_10_N43_00_E024_00_DEM.tif', f'{D}/copertura/ESA_WorldCover_10m_2021_v200_N42E024_Map.tif',
               43.47, 24.58, rot_deg=90, mirror=True)
    B = Source(f'{D}/dem/Copernicus_DSM_COG_10_N44_00_E028_00_DEM.tif', f'{D}/copertura/ESA_WorldCover_10m_2021_v200_N42E027_Map.tif',
               44.857, 28.070, rot_deg=0, mirror=False)
    C = Source(f'{D}/dem/Copernicus_DSM_COG_10_N49_00_E072_00_DEM.tif', f'{D}/copertura/ESA_WorldCover_10m_2021_v200_N48E072_Map.tif',
               49.705, 72.610, rot_deg=35, mirror=False)

    # Griglia della mappa e deformazione del dominio (ampiezza ~300 m, lunghezza d'onda ~6 km).
    y, x = np.meshgrid((np.arange(N)[::-1] + 0.5) * STEP, (np.arange(N) + 0.5) * STEP, indexing='ij')
    wx = smooth_noise(rng, 6, N) * 300.0
    wy = smooth_noise(rng, 6, N) * 300.0
    xs, ys = x + wx, y + wy
    u, v = xs - SIZE / 2, ys - SIZE / 2

    print('zona A (base)…')
    hA = A.height(u, v)
    lcA = A.landcover(u, v)
    print('zona B (fiume)…')
    # Fascia del fiume: x 9–25 km della mappa ↔ 16 km attorno al centro di B (piana a ovest, altopiano a est).
    # Il riquadro di B copre 44,70–45,00 N: la fascia si allunga del 7% in verticale per restare dentro i dati.
    uB = (xs - 17000.0)
    vB = v * 0.93
    hB = B.height(uB, vB)
    lcB = B.landcover(uB, vB)
    # Il riquadro di B ha dati solo a est di 28,00° (x ≈ 11,5 km): la fascia parte da lì, con bordi irregolari.
    edge_l = 11600 + np.abs(smooth_noise(rng, 8, N)) * 700
    edge_r = 24000 + smooth_noise(rng, 8, N) * 700
    band = smoothstep(edge_l, edge_l + 1600, xs) * (1 - smoothstep(edge_r - 1500, edge_r, xs))
    # Confini irregolari fra le zone: soglia perturbata da rumore fine (niente cuciture dritte).
    jitter = smooth_noise(rng, 40, N) * 0.18
    # Livello di base: il fiume di B deve essere il collettore più basso, con le valli della base come affluenti.
    # Le valli della zona A scendono fino a 100 m sotto la piana di B: il rilievo di A viene scalato al 55% (valli
    # profonde ~50 m, come le balki della steppa) e il suo fondo portato appena sopra la piana del fiume.
    river_B = float(np.median(hB[(lcB == 80) & (band > 0.9)]))
    a_low = float(np.percentile(hA, 2))
    hA = river_B + 8.0 + (hA - a_low) * A_RELIEF
    hA = smooth_max(hA, river_B + 3.0, 2.0)
    edge = (np.abs(xs - 10000) < 1000) | (np.abs(xs - 24000) < 1000)
    off = float(np.median(hB[edge]) - np.median(hA[edge]))  # solo informativo: scarto residuo ai bordi della fascia
    # La piana alluvionale di B (sotto i 15 m) prevale sulla base anche nella zona di raccordo.
    plain = blur(((hB < 15) & (xs > edge_l)).astype(np.float32), 300 / STEP)
    # Verso ovest la piana finisce col bordo dei dati di B: si raccorda alla base su ~1,5 km a partire da una linea
    # sinuosa (versante della valle), non con una scarpata dritta. Rumore a parte per non cambiare il resto della mappa.
    rng_edge = np.random.default_rng(SEED + 1)
    edge_p = np.maximum(edge_l + 150, edge_l + 700 + smooth_noise(rng_edge, 24, N) * 450 + smooth_noise(rng_edge, 64, N) * 120)
    band = np.maximum(band, smoothstep(0.15, 0.6, plain) * smoothstep(edge_p, edge_p + 1500, xs))
    h = (1 - band) * hA + band * hB
    lc = np.where(band + jitter > 0.5, lcB, lcA)

    print('zona C (rilievi minerari)…')
    # Solo il rilievo locale (cumuli di scorie, scavi) entro 8 × 8 km a sud-est.
    cx, cy = 27500.0, 5500.0
    uC, vC = xs - cx, ys - cy
    win = (np.abs(uC) < 5000) & (np.abs(vC) < 5000)
    hC = np.zeros_like(h)
    lcC = np.zeros_like(lc)
    sub = np.ix_(win.any(axis=1), win.any(axis=0))
    hc = C.height(uC[sub], vC[sub])
    hC[sub] = hc - blur(hc, 1500 / STEP)
    lcC[sub] = C.landcover(uC[sub], vC[sub])
    mC = (1 - smoothstep(3000, 4000, np.abs(uC))) * (1 - smoothstep(3000, 4000, np.abs(vC)))
    h = h + mC * hC
    # Della zona C restano il rilievo e i suoi elementi tipici (suolo nudo dei cumuli, acqua e zone umide delle cave).
    lc = np.where((mC + jitter > 0.5) & np.isin(lcC, (60, 80, 90)), lcC, lc)

    # Prosecuzione del fiume verso il bordo sud: oltre la fascia i dati di B non coprono più il suo corso.
    water = (lc == 80) & (band > 0.95)
    # Il fiume è lo specchio d'acqua connesso più grande (non una lanca o uno stagno vicino al bordo dei dati).
    k = 5  # etichette su una griglia di 50 m: abbastanza fine per l'alveo, veloce in Python puro
    lab = components(water[::k, ::k])
    sizes = np.bincount(lab.ravel())
    sizes[0] = 0
    main = np.repeat(np.repeat(lab == sizes.argmax(), k, axis=0), k, axis=1)[:N, :N] & water
    river_level = float(np.median(h[main]))
    # Punto in cui il fiume vero tocca il bordo dei dati a sud-ovest: punto più a ovest del fiume nella metà sud.
    south = main & (y < 12000)
    cols = np.where(south.any(axis=0))[0]
    c0 = cols.min()
    rr = np.where(south[:, c0:c0 + 8].any(axis=1))[0]
    start = (float(x[0, c0]), float(y[int(rr.mean()), 0]))
    # Larghezza dell'acqua al punto d'uscita, per proseguire con la stessa ampiezza.
    width = float(south[:, c0:c0 + 30].sum(axis=0).max() * STEP)
    m = rng.standard_normal((7, 2)) * 150.0
    sx, sy = start
    route = np.array([(sx + 300, sy), (sx - 900, sy - 500), (sx - 2200, sy - 900), (sx - 3300, sy - 2000),
                      (sx - 4600, sy - 2700), (sx - 5300, sy - 3900), (sx - 5600, -400)], float)
    route[1:-1] += m[1:-1]
    carve_river(h, lc, x, y, route, river_level, river_level - 2.0, bed=max(200.0, width), plain=max(700.0, 2.2 * width))
    print(f'prosecuzione del fiume da x {sx / 1000:.1f} km, y {sy / 1000:.1f} km, larghezza {width:.0f} m')

    # Il costruito reale non entra: i nostri villaggi li mettiamo noi.
    lc = np.where(lc == 50, 40, lc).astype(np.uint8)
    h = h.astype(np.float32)
    hmin0 = float(h.min())
    h -= hmin0  # quota minima a zero
    np.save(f'{OUT}/altezze_10m.npy', h)
    np.save(f'{OUT}/copertura_10m.npy', lc)

    # Anteprima: ombreggiatura × colore della copertura, 1600 × 1600.
    k = 2
    hs = h[::k, ::k]
    gy, gx = np.gradient(hs, STEP * k)
    az, alt = np.radians(315), np.radians(40)
    slope = np.arctan(np.hypot(gx, gy))
    aspect = np.arctan2(-gx, gy)
    shade = np.clip(np.sin(alt) * np.cos(slope) + np.cos(alt) * np.sin(slope) * np.cos(az - aspect), 0, 1)
    pal = np.zeros((256, 3))
    for c, rgb in COLORS.items():
        pal[c] = rgb
    col = pal[lc[::k, ::k]]
    rgb = np.clip(col * (0.35 + 0.75 * shade[..., None]), 0, 255)
    write_png(f'{OUT}/anteprima.png', rgb)
    vals, cnt = np.unique(lc, return_counts=True)
    print(f'quota 0–{h.max():.0f} m; piana del fiume di B a {river_B:.1f} m; scarto residuo ai bordi della fascia {off:+.0f} m')
    rl = river_level - hmin0
    land = (lc != 80) & (lc != 90) & (mC < 0.5)
    print(f'terra sotto il fiume ({rl:.1f} m): {(land & (h < rl - 1)).mean() * 100:.2f}% della mappa (escluse acqua, zone umide e cave)')
    print('copertura: ' + ', '.join(f'{v}:{100 * c / lc.size:.0f}%' for v, c in zip(vals, cnt) if 100 * c / lc.size >= 1))


if __name__ == '__main__':
    main()
