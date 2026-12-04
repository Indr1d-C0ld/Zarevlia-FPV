"""Velivoli nostri: il drone madre Albatra-M (design/11), ala fissa che porta due FPV nei vani sotto l'ala e fa da
ripetitore, e il quadricottero Vespra-7 del giocatore con la sua elica da 7 pollici e il disco che la sostituisce quando
gira veloce. Modelli procedurali, senza riferimenti a velivoli reali e senza armi.

Convenzioni: metri, muso verso +x, origine nel baricentro (il simulatore mette lì la posizione del velivolo; il vano
di rilascio è a (0,1, 0, −0,35)), z in su. Materiali condivisi con i mezzi: Carrozzeria (in gioco diventa
Carrozzeria_U), Metallo_scuro, Metallo_chiaro.

Scrive <dati>/modelli/velivoli/<nome>.glb, dimensioni.json e le anteprime PNG.

Uso: python3 -I aircraft.py [--senza-anteprime]"""
import json, math, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mesh import Mesh

OUT = '/media/randolph/Data/Melchior-dati/modelli/velivoli'
CAR, SCURO, CHIARO = 'Carrozzeria', 'Metallo_scuro', 'Metallo_chiaro'
GOMMA, SIGLA, ELICA, DISCO = 'Gomma', 'Sigla', 'Elica', 'Disco_elica'
# Vespra-7: semidiagonale del telaio (come sim/src/presets.cpp: quadX(0,150)), raggio dell'elica da 7 pollici e quota
# del piano delle eliche sopra il baricentro. Il gioco usa gli stessi numeri per mettere eliche e telecamera.
VESPRA_ARM, PROP_R, PROP_Z = 0.150 / math.sqrt(2.0), 0.089, 0.020


def volume(m):
    """Volume con segno della mesh (positivo se le facce guardano in fuori)."""
    v = 0.0
    for P, _, I in m.sections.values():
        if not P:
            continue
        V = np.concatenate(P)
        for a, b, c in I:
            v += float(V[a] @ np.cross(V[b], V[c])) / 6.0
    return v


def loft(m, mat, rings, smooth=True):
    """Superficie chiusa fra anelli successivi (stesso numero di punti). Il verso delle facce si corregge da solo."""
    def make(rs):
        p = Mesh()
        n = len(rs[0])
        V = np.concatenate([np.asarray(r, float) for r in rs])
        f = [(i * n + k, i * n + (k + 1) % n, (i + 1) * n + (k + 1) % n, (i + 1) * n + k) for i in range(len(rs) - 1) for k in range(n)]
        p.add(mat, V, f, smooth=smooth)
        p.add(mat, V, [tuple(range(n - 1, -1, -1)), tuple(range(len(V) - n, len(V)))])
        return p
    p = make(rings)
    if volume(p) < 0:
        p = make([r[::-1] for r in rings])
    m.merge(p)


def ellipse(x, hw, hh, zc=0.0, n=12):
    return [(x, hw * math.cos(2 * math.pi * k / n), zc + hh * math.sin(2 * math.pi * k / n)) for k in range(n)]


def airfoil(le, chord, t=0.12):
    """Profilo alare (x, z) con il bordo d'attacco in x = le: dorso curvo, ventre quasi piatto."""
    pts = [(0.0, 0.0), (0.04, 0.45), (0.15, 0.85), (0.35, 1.0), (0.65, 0.65), (1.0, 0.05),
           (0.65, -0.18), (0.35, -0.32), (0.15, -0.34), (0.04, -0.22)]
    return [(le - u * chord, v * t * chord * 0.6) for u, v in pts]


def wing(m, mat, stations, t=0.12):
    """Ala o piano di coda: stazioni (y, bordo d'attacco x, corda, z)."""
    loft(m, mat, [[(x, y, z + dz) for x, dz in airfoil(le, c, t)] for y, le, c, z in stations])


def fin(m, mat, stations, t=0.10):
    """Deriva: stazioni (z, bordo d'attacco x, corda), profilo simmetrico nello spessore y."""
    rings = []
    for z, le, c in stations:
        rings.append([(le - u * c, s * v * t * c * 0.5, z) for u, v, s in
                      [(0, 0, 1), (0.1, 0.8, 1), (0.35, 1, 1), (0.7, 0.6, 1), (1, 0.05, 1), (0.7, 0.6, -1), (0.35, 1, -1), (0.1, 0.8, -1)]])
    loft(m, mat, rings)


def rod(m, mat, p0, p1, r0, r1=None, segs=8):
    p0, p1 = np.asarray(p0, float), np.asarray(p1, float)
    d = p1 - p0
    L = float(np.linalg.norm(d))
    z = d / L
    a = np.array([0.0, 1.0, 0.0]) if abs(z[1]) < 0.9 else np.array([1.0, 0.0, 0.0])
    x = np.cross(a, z)
    x /= np.linalg.norm(x)
    R = np.column_stack([x, np.cross(z, x), z])
    m.cylinder(mat, r0, r0 if r1 is None else r1, L, segs=segs, center=p0, R=R, caps=True)


def albatra_m():
    m = Mesh()
    # Fusoliera a goccia, 1,75 m: muso tondo, sezione massima sotto l'ala, coda rastremata verso la trave.
    loft(m, CAR, [ellipse(0.95, 0.025, 0.025), ellipse(0.88, 0.08, 0.08), ellipse(0.70, 0.125, 0.13), ellipse(0.40, 0.15, 0.165),
                  ellipse(0.00, 0.155, 0.17), ellipse(-0.40, 0.13, 0.15, 0.01), ellipse(-0.70, 0.085, 0.10, 0.03), ellipse(-0.82, 0.05, 0.055, 0.05)])
    # Ogiva ed elica traente a due pale.
    rod(m, SCURO, (0.94, 0, 0), (1.04, 0, 0), 0.045, 0.012, segs=10)
    for s in (1, -1):
        loft(m, SCURO, [[(0.99, s * 0.03, -0.022), (1.00, s * 0.03, 0.022), (0.985, s * 0.03, 0.0)],
                        [(0.992, s * 0.17, -0.03), (1.004, s * 0.17, 0.016), (0.99, s * 0.17, 0.0)],
                        [(0.995, s * 0.30, -0.012), (1.000, s * 0.30, 0.008), (0.994, s * 0.30, 0.0)]], smooth=False)
    # Ala alta, apertura 3,6 m, rastremata, con 3° di diedro e le estremità rialzate.
    d = math.tan(math.radians(3.0))
    z0 = 0.17
    st = [(-1.86, 0.02, 0.10, z0 + 1.80 * d + 0.16), (-1.78, 0.10, 0.24, z0 + 1.78 * d), (-0.9, 0.18, 0.36, z0 + 0.9 * d), (0.0, 0.22, 0.44, z0),
          (0.9, 0.18, 0.36, z0 + 0.9 * d), (1.78, 0.10, 0.24, z0 + 1.78 * d), (1.86, 0.02, 0.10, z0 + 1.80 * d + 0.16)]
    wing(m, CAR, st)
    # Carenatura fra ala e fusoliera.
    loft(m, CAR, [ellipse(0.30, 0.09, 0.03, 0.17, n=8), ellipse(0.0, 0.11, 0.05, 0.17, n=8), ellipse(-0.30, 0.07, 0.03, 0.17, n=8)])
    # Trave di coda e impennaggi: piano orizzontale e deriva.
    rod(m, SCURO, (-0.78, 0, 0.05), (-1.72, 0, 0.09), 0.032, 0.022, segs=10)
    wing(m, CAR, [(-0.50, -1.50, 0.16, 0.10), (0.0, -1.46, 0.22, 0.10), (0.50, -1.50, 0.16, 0.10)], t=0.10)
    fin(m, CAR, [(0.09, -1.40, 0.30), (0.34, -1.50, 0.22), (0.50, -1.58, 0.13)])
    # Due vani per gli FPV sotto l'ala, ai lati della fusoliera, con i portelli aperti verso il basso; pattino ventrale.
    for s in (1, -1):
        m.box(SCURO, (0.50, 0.20, 0.13), center=(0.10, s * 0.27, -0.03))
        rod(m, CHIARO, (0.10, s * 0.27, 0.035), (0.14, s * 0.27, 0.19), 0.018, segs=6)
        m.box(CHIARO, (0.46, 0.012, 0.10), center=(0.10, s * 0.375, -0.13))
    m.box(SCURO, (0.60, 0.03, 0.035), center=(0.25, 0, -0.185))
    # Carico radio: due fruste sotto le semiali (comando), antenna a pannello sul dorso (video verso la stazione) e
    # torretta della telecamera sotto il muso.
    for s in (1, -1):
        rod(m, SCURO, (0.05, s * 1.05, z0 + 1.05 * d - 0.01), (0.05, s * 1.05, z0 + 1.05 * d - 0.30), 0.008, 0.004, segs=5)
    m.box(SCURO, (0.16, 0.12, 0.02), center=(-0.25, 0, 0.215))
    rod(m, SCURO, (0.62, 0, -0.12), (0.62, 0, -0.20), 0.055, 0.045, segs=10)
    return m


def vespra7():
    """Quadricottero a X da 7 pollici, senza eliche (sono componenti a parte, che girano). Origine nel baricentro."""
    m = Mesh()
    a = VESPRA_ARM
    # Piastre del telaio e blocco dell'elettronica fra le due.
    m.box(CAR, (0.21, 0.050, 0.004), center=(0.0, 0, -0.012))
    m.box(CAR, (0.17, 0.044, 0.003), center=(-0.005, 0, 0.020))
    m.box(SCURO, (0.060, 0.038, 0.026), center=(-0.015, 0, 0.004))
    for sx in (0.07, -0.085):
        for sy in (0.018, -0.018):
            rod(m, CHIARO, (sx, sy, -0.010), (sx, sy, 0.019), 0.0028, segs=6)
    # Bracci verso i quattro motori, motori e piedini.
    for sx in (1, -1):
        for sy in (1, -1):
            m.box(CAR, (0.150, 0.016, 0.006), center=(sx * a * 0.52, sy * a * 0.52, -0.012), yaw=math.atan2(sy, sx))
            rod(m, SCURO, (sx * a, sy * a, -0.009), (sx * a, sy * a, 0.004), 0.0150, segs=14)
            rod(m, CHIARO, (sx * a, sy * a, 0.004), (sx * a, sy * a, 0.015), 0.0165, 0.0150, segs=14)
            rod(m, SCURO, (sx * a, sy * a, 0.015), (sx * a, sy * a, PROP_Z + 0.004), 0.0040, segs=8)
            rod(m, GOMMA, (sx * a, sy * a, -0.027), (sx * a, sy * a, -0.015), 0.007, 0.009, segs=8)
    # Batteria sopra, con la fascia; modulo GPS dietro.
    m.box(GOMMA, (0.125, 0.046, 0.036), center=(-0.012, 0, 0.040))
    m.box(SIGLA, (0.022, 0.048, 0.038), center=(-0.012, 0, 0.040))
    rod(m, SCURO, (-0.088, 0, 0.022), (-0.088, 0, 0.030), 0.016, segs=12)
    # Gabbia della telecamera a prua: due fiancate e il corpo; l'obiettivo guarda in avanti e in su di 25°. Sta quasi
    # 2 cm sopra il piano delle eliche: dall'obiettivo le estremità dei dischi anteriori entrano negli angoli bassi
    # dell'immagine (da sotto coprirebbero mezzo cielo, nello stesso piano si vedrebbero di taglio).
    for sy in (0.0185, -0.0185):
        m.box(CAR, (0.036, 0.003, 0.058), center=(0.094, sy, 0.018))
    m.box(SCURO, (0.022, 0.030, 0.024), center=(0.092, 0, 0.032))
    t = math.radians(25.0)
    rod(m, GOMMA, (0.100, 0, 0.032), (0.100 + 0.014 * math.cos(t), 0, 0.032 + 0.014 * math.sin(t)), 0.009, segs=12)
    # Antenne a poppa: video (stelo con il fungo) e le due del ricevitore a V.
    rod(m, SCURO, (-0.095, 0, 0.018), (-0.135, 0, 0.085), 0.0022, segs=5)
    rod(m, CHIARO, (-0.135, 0, 0.085), (-0.142, 0, 0.097), 0.011, segs=10)
    for sy in (1, -1):
        rod(m, SCURO, (-0.100, sy * 0.012, -0.010), (-0.150, sy * 0.060, 0.020), 0.0015, segs=4)
    return m


def elica_7():
    """Elica tripala da 7 pollici: mozzo e tre pale rastremate con il passo che cala verso l'estremità. Origine nel
    centro del mozzo, asse z. Si vede ferma o lenta; ai giri di volo la sostituisce il disco."""
    m = Mesh()
    rod(m, ELICA, (0, 0, -0.004), (0, 0, 0.004), 0.0075, segs=12)
    for k in range(3):
        c, s = math.cos(2 * math.pi * k / 3), math.sin(2 * math.pi * k / 3)
        rings = []
        for r, chord, pitch, th in ((0.006, 0.010, 32.0, 0.0030), (0.030, 0.019, 22.0, 0.0022), (0.062, 0.016, 13.0, 0.0015), (PROP_R, 0.007, 8.0, 0.0009)):
            p = math.radians(pitch)
            pts = []
            for u, w in ((0.5, 0.5), (-0.5, 0.5), (-0.5, -0.5), (0.5, -0.5)):
                y, z = u * chord * math.cos(p) - w * th * math.sin(p), u * chord * math.sin(p) + w * th * math.cos(p)
                pts.append((r * c - y * s, r * s + y * c, z))
            rings.append(pts)
        loft(m, ELICA, rings, smooth=False)
    return m


def disco_elica():
    """Disco sottile grande quanto l'elica: in gioco è semitrasparente e sta al posto dell'elica quando gira veloce."""
    m = Mesh()
    m.cylinder(DISCO, PROP_R, PROP_R, 0.0016, segs=40, center=(0, 0, -0.0008), caps=True)
    return m


MODELS = {'albatra_m': (albatra_m, (2.76, 3.72, 0.70)), 'vespra7': (vespra7, (0.31, 0.25, 0.125)), 'elica_7': (elica_7, (0.14, 0.16, 0.009)),
          'disco_elica': (disco_elica, (0.178, 0.178, 0.0016))}


def build():
    os.makedirs(OUT, exist_ok=True)
    dims, errori = {}, []
    for name, (fn, attese) in MODELS.items():
        m = fn()
        lo, hi = m.bounds()
        size = hi - lo
        m.write_glb(f'{OUT}/{name}.glb', name)
        mats = sorted(k for k, s in m.sections.items() if s[2])
        dims[name] = {'tipo': 'velivolo', 'l': round(float(size[0]), 3), 'w': round(float(size[1]), 3), 'h': round(float(size[2]), 3),
                      'triangoli': m.triangles(), 'materiali': mats, 'origine': 'baricentro'}
        print(f'{name}: {size[0]:.2f} × {size[1]:.2f} × {size[2]:.2f} m, {m.triangles()} triangoli, {" ".join(mats)}')
        for k, (v, att) in enumerate(zip(size, attese)):
            if abs(v - att) > 0.12 * att:
                errori.append(f'{name}: misura {"lwh"[k]} = {v:.2f} m, attesa {att}')
        if set(mats) - {CAR, SCURO, CHIARO, GOMMA, SIGLA, ELICA, DISCO}:
            errori.append(f'{name}: materiali fuori elenco')
    json.dump(dims, open(f'{OUT}/dimensioni.json', 'w'), indent=1)
    for e in errori:
        print('ERRORE ' + e)
    return not errori


def previews():
    import preview
    from PIL import Image
    for n in MODELS:
        g = preview.read_glb(f'{OUT}/{n}.glb')
        a = preview.render(g, W=900, H=560, yaw_deg=-35.0, pitch_deg=22.0, light=(0.5, -0.6, 0.7), cull=True)
        b = preview.render(g, W=900, H=560, yaw_deg=-140.0, pitch_deg=-18.0, light=(0.5, -0.6, 0.7), cull=True)
        img = np.concatenate([a, b], axis=1)
        Image.fromarray(np.clip(img * 255, 0, 255).astype(np.uint8)).save(f'{OUT}/anteprima_{n}.png')


if __name__ == '__main__':
    ok = build()
    if '--senza-anteprime' not in sys.argv:
        previews()
    sys.exit(0 if ok else 1)
