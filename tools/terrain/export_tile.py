"""Esporta il terreno ricomposto per un Landscape di Unreal: un riquadro (4 km a 1 m) o la mappa intera (32 km a 2 m).

Uso: python3 -I export_tile.py [x0_km] [y0_km] [nome] [lato_m] [passo_m]   (angolo sud-ovest, in km della mappa)
     riquadro: export_tile.py 21 18 riquadro_01                 (4032 m a 1 m, 4033 × 4033 vertici)
     mappa:    export_tile.py 0 0 zarevlia 32004 2              (16 003 × 16 003 vertici, centrata sull'origine)
Uscite in <dati>/riquadri/: <nome>.r16 (uint16 little-endian, riga 0 = nord), <nome>.json (scala, quote, partenza,
acqua, strati, sezioni del Landscape, spostamento), <nome>_<strato>.r8 (pesi 0–255 degli strati del materiale),
<nome>_alberi.csv (x, y, z in cm, altezza e diametro della chioma in m, rotazione in gradi), <nome>_acqua.csv (pezze
d'acqua: x, y, z in cm e scala del piano). Le posizioni sono già nel sistema del mondo (spostamento compreso).

Codifica di Unreal: quota (cm) = (valore − 32768) / 128 × scala Z dell'attore; l'attore sta alla quota media."""
import json, os, sys
import numpy as np
from scipy import ndimage
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compose import smooth_noise, blur, components, write_png
import fields
import grading
import villages

DATA = '/media/randolph/Data/Melchior-dati/terreno'
STEP_IN = 10.0


def bicubic_grid(a, rows, cols):
    """Interpolazione bicubica (Catmull–Rom) della griglia a in coordinate frazionarie rows (vettore) × cols (vettore)."""
    def weights(f):
        return np.stack([(-f ** 3 + 2 * f ** 2 - f) / 2, (3 * f ** 3 - 5 * f ** 2 + 2) / 2, (-3 * f ** 3 + 4 * f ** 2 + f) / 2, (f ** 3 - f ** 2) / 2])
    ri, ci = np.floor(rows).astype(int), np.floor(cols).astype(int)
    wr, wc = weights(rows - ri), weights(cols - ci)
    R = a.shape[0] - 1
    C = a.shape[1] - 1
    tmp = sum(wr[k][:, None] * a[np.clip(ri - 1 + k, 0, R)][:, :] for k in range(4))
    return sum(wc[k][None, :] * tmp[:, np.clip(ci - 1 + k, 0, C)] for k in range(4))


PATCH = 16             # lato delle pezze d'acqua (m)


def water_patches(h, wet, block, radius=7):
    """Quota dell'acqua per blocchi di PATCH m (NaN dove non c'è acqua). Mediana delle quote dell'acqua nel blocco,
    poi mediana sui blocchi dello stesso specchio d'acqua entro radius blocchi: il pelo segue piano la pendenza del
    fiume, senza i salti delle sponde (dove l'interpolazione mescola acqua e terra), e gli stagni separati tengono la
    loro quota. Si scartano i blocchi dove più di un quarto della terra starebbe 2 m sotto il pelo."""
    import warnings
    nb = (h.shape[0] - 1) // block
    hb = h[:nb * block, :nb * block].reshape(nb, block, nb, block).transpose(0, 2, 1, 3).reshape(nb, nb, -1).astype(np.float32)
    wb = wet[:nb * block, :nb * block].reshape(nb, block, nb, block).transpose(0, 2, 1, 3).reshape(nb, nb, -1)
    with warnings.catch_warnings():
        warnings.simplefilter('ignore', RuntimeWarning)
        med = np.nanmedian(np.where(wb, hb, np.nan), axis=2)
        lab = components(np.isfinite(med))
        k = 2 * radius + 1
        pad_m = np.pad(med, radius, constant_values=np.nan)
        pad_l = np.pad(lab, radius)
        near = np.stack([np.where(pad_l[i:i + nb, j:j + nb] == lab, pad_m[i:i + nb, j:j + nb], np.nan)
                         for i in range(k) for j in range(k)])
        level = np.where(np.isfinite(med), np.nanmedian(near, axis=0), np.nan)
        sunk = ((hb < level[..., None] - 2.0) & ~wb).sum(axis=2) / np.maximum((~wb).sum(axis=2), 1)
    level[(wb.mean(axis=2) < 0.05) | (sunk > 0.25)] = np.nan
    return level


def smooth_classes(lc10, rows, cols):
    """Copertura del suolo sulla griglia fine senza i gradini di 10 m del dato: per ogni classe una maschera 0–1
    appena sfumata e interpolata, poi la classe con il valore più alto (confini curvi e diagonali, angoli arrotondati)."""
    r0, r1 = max(0, int(rows.min()) - 3), min(lc10.shape[0], int(rows.max()) + 4)
    c0, c1 = max(0, int(cols.min()) - 3), min(lc10.shape[1], int(cols.max()) + 4)
    sub = lc10[r0:r1, c0:c1]
    best = np.full((rows.size, cols.size), -1.0, np.float32)
    out = np.zeros((rows.size, cols.size), np.uint8)
    for cls in np.unique(sub):
        m = bicubic_grid(blur((sub == cls).astype(np.float32), 1).astype(np.float64), rows - r0, cols - c0).astype(np.float32)
        better = m > best
        best = np.where(better, m, best)
        out[better] = cls
    return out


def section_quads(quads):
    """Quad per sezione del Landscape (componenti da 2 × 2 sezioni) che dividono esattamente il lato."""
    for q in (127, 63):
        if quads % (2 * q) == 0 and quads // (2 * q) <= 64:
            return q
    raise SystemExit(f'lato di {quads} quad non divisibile in componenti da 2 × 2 sezioni di 63 o 127 quad')


def main():
    x0 = float(sys.argv[1]) * 1000 if len(sys.argv) > 1 else 21000.0
    y0 = float(sys.argv[2]) * 1000 if len(sys.argv) > 2 else 18000.0
    name = sys.argv[3] if len(sys.argv) > 3 else 'riquadro_01'
    side = float(sys.argv[4]) if len(sys.argv) > 4 else 4032.0
    step = float(sys.argv[5]) if len(sys.argv) > 5 else 1.0
    size = int(round(side / step)) + 1
    sq = section_quads(size - 1)
    whole = side > 16000          # la mappa intera sta centrata sull'origine del mondo (precisione, streaming)
    offset_cm = -0.5 * side * 100.0 if whole else 0.0
    out = f'{DATA}/riquadri'
    os.makedirs(out, exist_ok=True)
    h10 = np.load(f'{DATA}/composto/altezze_10m.npy')
    lc10 = np.load(f'{DATA}/composto/copertura_10m.npy')
    n10 = h10.shape[0]
    # Coordinate dei vertici (riga 0 = nord) nella griglia a 10 m (riga 0 = nord, centro della cella a +5 m).
    ys = y0 + side - np.arange(size) * step          # metri, da nord a sud
    xs = x0 + np.arange(size) * step
    rows = (n10 * STEP_IN - ys) / STEP_IN - 0.5
    cols = xs / STEP_IN - 0.5
    print(f'{name}: {size} × {size} vertici a {step:g} m, sezioni di {sq} quad')
    h = bicubic_grid(h10.astype(np.float64), rows, cols)
    lc = smooth_classes(lc10, rows, cols)
    del h10
    # Campi della steppa (fields.py): coltura per punto, filari frangivento e carrarecce, solo dentro i coltivi.
    crop, belt, track, field_ang = fields.layout_grid(xs, ys)
    belt &= lc == 40
    track &= np.isin(lc, (30, 40))

    # Alveo: 2,5 m sotto il pelo dell'acqua, con sponde raccordate (la superficie dell'acqua la mette il gioco).
    wet = lc == 80
    water = wet.astype(np.float32)
    water_level = float(np.median(h[wet])) if wet.any() else float(h.min())
    block = int(round(PATCH / step))
    level = water_patches(h, wet, block)
    h -= 2.5 * blur(water, 6 / step)
    # Microrilievo procedurale (i dati a 10 m sarebbero lisci in FPV a bassa quota), più debole sull'acqua: lunghezze
    # d'onda di 40, 20, 10 e 5 m, solo quelle che il passo della griglia può rappresentare.
    rng = np.random.default_rng(int(x0 * 7 + y0))
    detail = np.zeros(h.shape, np.float32)
    for amp, wavelength in ((0.55, 40.0), (0.28, 20.0), (0.14, 10.0), (0.07, 5.0)):
        if wavelength >= 4 * step:
            detail += amp * smooth_noise(rng, int(round(side / wavelength)), size).astype(np.float32)
    h += detail * (1 - 0.8 * blur(water, 8 / step))
    del detail
    # Strade e ferrovie (roads.py): rilevato raccordato al terreno; via filari e carrarecce dove passano.
    ab_path = f'{DATA}/composto/abitati.json'
    ab = json.load(open(ab_path)) if os.path.exists(ab_path) else {'edifici': [], 'vie': []}
    streets = [{'tipo': 'secondaria', 'punti': v['punti']} for v in ab['vie']]
    roads = grading.apply(h, xs, ys, step, streets)
    belt &= ~roads.clear
    track &= ~roads.surface
    # Edifici di questo riquadro (villages.py): sgombero di alberi e filari, cortili, fondazioni.
    inside = lambda e: xs[0] - 50 <= e['x'] <= xs[-1] + 50 and ys[-1] - 50 <= e['y'] <= ys[0] + 50
    blds = [e for e in ab['edifici'] if inside(e)]
    built = np.zeros(h.shape, bool)
    for e in blds:
        for cx, cy, r in villages.footprint_circles(e['x'], e['y'], e['l'], e['w'], e['yaw'], margin=5.0):
            c0, r0 = (cx - xs[0]) / step, (ys[0] - cy) / step
            rr0, rr1 = int(max(0, r0 - r / step - 1)), int(min(size, r0 + r / step + 2))
            cc0, cc1 = int(max(0, c0 - r / step - 1)), int(min(size, c0 + r / step + 2))
            if rr0 >= rr1 or cc0 >= cc1:
                continue
            yy, xx = np.mgrid[rr0:rr1, cc0:cc1]
            built[rr0:rr1, cc0:cc1] |= np.hypot(xx - c0, yy - r0) * step < r
    belt &= ~built

    hmin, hmax = float(h.min()), float(h.max())
    hmid = 0.5 * (hmin + hmax)
    scale_z = (hmax - hmin + 4.0) * 100.0 * 128.0 / 65000.0
    v = np.clip(np.rint(32768 + (h - hmid) * 100.0 * 128.0 / scale_z), 0, 65535).astype('<u2')
    v.tofile(f'{out}/{name}.r16')
    del v

    # Strati del materiale: pesi sfumati su ~3 m e normalizzati a 255. Sotto i filari suolo di bosco; le carrarecce
    # (Sterrato) prevalgono su tutto il resto.
    layers = {'Coltivi': (40,), 'Prato': (20, 30, 100), 'Bosco': (10,), 'Nudo': (60, 70), 'Umido': (90, 95), 'Alveo': (80,), 'Sterrato': (),
              'Asfalto': ()}
    masks = {k: np.isin(lc, cls) for k, cls in layers.items()}
    masks['Coltivi'] &= ~belt
    masks['Bosco'] |= belt
    road_surface = roads.surface
    for k in masks:                      # carreggiate e carrarecce prevalgono su tutto il resto
        masks[k] &= ~(road_surface | track)
    masks['Asfalto'] = road_surface & (roads.kind == 1)
    masks['Sterrato'] = track | (road_surface & (roads.kind == 2))
    masks['Nudo'] |= road_surface & (roads.kind == 3)          # massicciata della ferrovia
    yard = built & ~road_surface         # cortili degli edifici: terra battuta
    for k in masks:
        if k not in ('Asfalto', 'Sterrato'):
            masks[k] &= ~yard
    masks['Sterrato'] |= yard
    w = {k: blur(m.astype(np.float32), max(1.0, (1.5 if k in ('Sterrato', 'Asfalto') else 3) / step)) for k, m in masks.items()}
    del masks
    tot = np.maximum(sum(w.values()), 1e-6)
    for k in layers:
        np.clip(np.rint(w[k] / tot * 255), 0, 255).astype(np.uint8).tofile(f'{out}/{name}_{k}.r8')
    del w, tot

    def world_cm(c, r):
        """Indici (anche frazionari) di colonna e riga → x, y del mondo in cm (y verso sud, come in Unreal)."""
        return c * step * 100 + offset_cm, r * step * 100 + offset_cm

    # Alberi nei boschi: griglia irregolare di ~9 m, solo dove la copertura è bosco e mai sotto il pelo dell'acqua.
    tstep = 9.0 / step
    gy, gx = np.mgrid[0:size - 1:tstep, 0:size - 1:tstep]
    gx = gx + rng.uniform(-0.45, 0.45, gx.shape) * tstep
    gy = gy + rng.uniform(-0.45, 0.45, gy.shape) * tstep
    rr, cc = np.clip(np.rint(gy).astype(int), 0, size - 1), np.clip(np.rint(gx).astype(int), 0, size - 1)
    lv = level[np.minimum(rr // block, level.shape[0] - 1), np.minimum(cc // block, level.shape[1] - 1)]
    keep = (lc[rr, cc] == 10) & ~(h[rr, cc] < np.nan_to_num(lv, nan=-1e9) + 0.3) & ~roads.clear[rr, cc] & ~built[rr, cc]
    tx, ty = world_cm(gx[keep], gy[keep])
    tz = h[rr[keep], cc[keep]] * 100
    # Specie per habitat, come nella foresta-steppa dell'Europa orientale (tools/models/trees.py; modello = specie × 3 + variante,
    # specie 0 pino, 1 quercia, 2 robinia, 3 salice, 4 pioppo, 5 betulla, 6 frassino):
    # - rive e golene (entro 150 m dall'acqua e meno di 8 m sopra il fiume): salice e pioppo;
    # - terrazzi sabbiosi della valle (meno di 25 m sopra il fiume): pino silvestre con betulla;
    # - altopiano e forre: querceto di farnia con frassino.
    kd = max(1, int(round(10 / step)))
    dist_w = ndimage.distance_transform_edt(~wet[::kd, ::kd]) * kd * step
    d_w = dist_w[np.minimum(rr[keep] // kd, dist_w.shape[0] - 1), np.minimum(cc[keep] // kd, dist_w.shape[1] - 1)]
    rel = h[rr[keep], cc[keep]] - water_level
    rng_m = np.random.default_rng(int(x0 * 7 + y0) + 3)
    u = rng_m.random(tx.size)
    species = np.where((d_w < 150) & (rel < 8), np.where(u < 0.5, 3, 4),
                       np.where(rel < 25, np.where(u < 0.75, 0, 5), np.where(u < 0.65, 1, 6)))
    # Variante: una per specie e per cella di 2 km (in Unreal ogni modello è un insieme di istanze per cella: con la
    # variante per albero le celle avrebbero 21 insiemi invece di 7, e il costo di disegno cresce con il loro numero).
    def cell_variant(mx_, my_, sp):
        return ((np.floor(mx_ / 2000).astype(int) * 7 + np.floor(my_ / 2000).astype(int) * 13 + sp * 5) % 3)
    model = species * 3 + cell_variant(xs[0] + gx[keep] * step, ys[0] - gy[keep] * step, species)
    height_k = np.array([1.1, 1.0, 1.0, 0.65, 1.3, 0.85, 1.05])[species]      # altezze per specie
    th = rng.uniform(11, 22, tx.size) * height_k
    tc = th * rng.uniform(0.35, 0.5, tx.size)
    yaw = rng.uniform(0, 360, tx.size)
    # Filari frangivento: alberi più fitti (~5 m) e più snelli, con un generatore a parte (i boschi non cambiano).
    rng_b = np.random.default_rng(int(x0 * 7 + y0) + 1)
    bstep = 5.0 / step
    gy, gx = np.mgrid[0:size - 1:bstep, 0:size - 1:bstep]
    gx = gx + rng_b.uniform(-0.35, 0.35, gx.shape) * bstep
    gy = gy + rng_b.uniform(-0.35, 0.35, gy.shape) * bstep
    rr, cc = np.clip(np.rint(gy).astype(int), 0, size - 1), np.clip(np.rint(gx).astype(int), 0, size - 1)
    keep = belt[rr, cc] & ~roads.clear[rr, cc] & ~built[rr, cc]
    bx, by = world_cm(gx[keep], gy[keep])
    bh = rng_b.uniform(10, 18, bx.size)
    n_belt = int(bx.size)
    tx, ty, tz = np.concatenate([tx, bx]), np.concatenate([ty, by]), np.concatenate([tz, h[rr[keep], cc[keep]] * 100])
    tc = np.concatenate([tc, bh * rng_b.uniform(0.25, 0.35, bx.size)])
    th = np.concatenate([th, bh])
    yaw = np.concatenate([yaw, rng_b.uniform(0, 360, bx.size)])
    # Filari: robinia, con un po' di frassino.
    belt_species = np.where(rng_m.random(bx.size) < 0.7, 2, 6)
    model = np.concatenate([model, belt_species * 3 + cell_variant(xs[0] + gx[keep] * step, ys[0] - gy[keep] * step, belt_species)])
    np.savetxt(f'{out}/{name}_alberi.csv', np.column_stack([tx, ty, tz, th, tc, yaw, model]),
               fmt=['%.0f', '%.0f', '%.0f', '%.1f', '%.1f', '%.0f', '%d'], delimiter=',')
    if not whole:
        np.save(f'{out}/{name}_copertura.npy', lc.astype(np.uint8))

    # Colture: texture di colore per lo strato dei coltivi (lato in potenza di 2, al massimo 8192), con una leggera
    # variazione dentro i campi. Fuori dai coltivi il colore medio, perché le mipmap non sporchino i bordi.
    cpx = min(8192, 1 << int(np.floor(np.log2(size - 1))))
    idx = np.clip(np.rint((np.arange(cpx) + 0.5) / cpx * (size - 1)).astype(int), 0, size - 1)
    cmap = fields.colors()[crop[idx][:, idx]]
    cmap *= (1 + 0.07 * smooth_noise(np.random.default_rng(int(x0 * 7 + y0) + 2), max(4, int(side / 60)), cpx))[..., None].astype(np.float32)
    cmap[~(lc[idx][:, idx] == 40)] = (0.33, 0.27, 0.12)
    # Canale alfa: direzione dei lati lunghi dei campi, per orientare le righe di semina nel materiale.
    rgb8 = np.clip(np.power(np.clip(cmap, 0, 1), 1 / 2.2) * 255 + 0.5, 0, 255).astype(np.uint8)
    write_png(f'{out}/{name}_colture.png', np.concatenate([rgb8, field_ang[idx][:, idx][..., None]], axis=-1))
    del cmap, crop, rgb8, field_ang
    # Pezze d'acqua: un piano di PATCH m per blocco con acqua, alla quota locale (le forme di base misurano 1 m).
    pr, pc = np.where(np.isfinite(level))
    px, py = world_cm((pc + 0.5) * block, (pr + 0.5) * block)
    np.savetxt(f'{out}/{name}_acqua.csv', np.column_stack([px, py, level[pr, pc] * 100, np.full(pr.size, PATCH + 0.4),
                                                           np.full(pr.size, PATCH + 0.4), np.ones(pr.size)]),
               fmt=['%.0f', '%.0f', '%.0f', '%.2f', '%.2f', '%.0f'], delimiter=',')

    # Ponti: impalcato (cubi di 1 m scalati, con la direzione) e pile (cilindri), nel sistema del mondo di Unreal.
    ytop = ys[0]
    deck_rows, pier_rows, dam_rows = [], [], []
    for b in roads.bridges:
        deck, piers, dam = grading.bridge_parts(b, water_level)
        for rows_, boxes in ((deck_rows, deck), (dam_rows, dam)):
            for x, y, z, L, W, T, ang in boxes:
                rows_.append(((x - x0) * 100 + offset_cm, (ytop - y) * 100 + offset_cm, z * 100, L, W, T, -np.degrees(ang)))
        for x, y, zb, H in piers:
            pier_rows.append(((x - x0) * 100 + offset_cm, (ytop - y) * 100 + offset_cm, (zb + H / 2) * 100, 2.5, 2.5, H, 0.0))

    # Binari: traversine in cemento ogni 55 cm e rotaie a scartamento di 1520 mm a tratti di ~10 m, sul rilevato della
    # ferrovia e sulle campate rimaste dei ponti ferroviari (dove la campata manca, i binari si interrompono).
    sleeper_rows, rail_rows = [], []
    rail_decks = [d for b in roads.bridges if b['tipo'] == 'ferrovia' for d in grading.deck_top(b, water_level)]
    rail_spans = [(b['da'], b['a']) for b in roads.bridges if b['tipo'] == 'ferrovia']

    def lay_track(P, Z):
        if len(P) < 2:
            return
        d = np.gradient(P, axis=0)
        d /= np.maximum(np.hypot(*d.T), 1e-9)[:, None]
        ang = np.arctan2(d[:, 1], d[:, 0])
        nrm = np.column_stack([-d[:, 1], d[:, 0]])
        for p, z, a in zip(P, Z, ang):
            sleeper_rows.append(((p[0] - x0) * 100 + offset_cm, (ytop - p[1]) * 100 + offset_cm, (z + 0.11) * 100, 0.25, 2.75, 0.18, -np.degrees(a)))
        for i in range(0, len(P) - 1, 18):
            j = min(i + 18, len(P) - 1)
            seg_len = float(np.hypot(*(P[j] - P[i])))
            if seg_len < 0.5:
                continue
            a = float(np.arctan2(P[j][1] - P[i][1], P[j][0] - P[i][0]))
            for side in (-0.76, 0.76):
                c = (P[i] + P[j]) / 2 + nrm[(i + j) // 2] * side
                rail_rows.append(((c[0] - x0) * 100 + offset_cm, (ytop - c[1]) * 100 + offset_cm, ((Z[i] + Z[j]) / 2 + 0.275) * 100,
                                  seg_len + 0.02, 0.07, 0.15, -np.degrees(a)))

    for r in json.load(open(grading.ROADS))['tracciati']:
        if r['tipo'] != 'ferrovia':
            continue
        P = grading._dense(r['punti'], 0.55)
        rr, cc = (ytop - P[:, 1]) / step, (P[:, 0] - xs[0]) / step
        inside = (rr >= 0) & (rr <= size - 1) & (cc >= 0) & (cc <= size - 1)
        for da, a_ in rail_spans:
            inside &= grading._seg_dist(P, da, a_) > 14.0
        Z = ndimage.map_coordinates(h, [np.clip(rr, 0, size - 1), np.clip(cc, 0, size - 1)], order=1, mode='nearest')
        idx = np.flatnonzero(inside)                 # tratti continui dentro il riquadro e fuori dai ponti
        for run in np.split(idx, np.flatnonzero(np.diff(idx) > 1) + 1):
            if len(run) > 1:
                lay_track(P[run], Z[run])
    for s0, s1, ztop in rail_decks:
        n_ = max(2, int(np.hypot(*(s1 - s0)) / 0.55))
        lay_track(np.column_stack([np.linspace(s0[0], s1[0], n_), np.linspace(s0[1], s1[1], n_)]), np.full(n_, ztop))

    for fname, rows_ in ((f'{name}_ponti.csv', deck_rows), (f'{name}_piloni.csv', pier_rows), (f'{name}_diga.csv', dam_rows),
                         (f'{name}_traversine.csv', sleeper_rows), (f'{name}_rotaie.csv', rail_rows)):
        np.savetxt(f'{out}/{fname}', np.array(rows_).reshape(-1, 7), fmt=['%.0f', '%.0f', '%.0f', '%.2f', '%.2f', '%.2f', '%.1f'], delimiter=',')

    # Edifici: fondazione al punto più basso dell'impronta, una lista per forma e materiale.
    groups = {}
    for e in blds:
        cs, sn = np.cos(e['yaw']), np.sin(e['yaw'])
        px_ = np.array([e['x']] + [e['x'] + a * cs * e['l'] / 2 - b * sn * e['w'] / 2 for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
        py_ = np.array([e['y']] + [e['y'] + a * sn * e['l'] / 2 + b * cs * e['w'] / 2 for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
        zz = ndimage.map_coordinates(h, [np.clip((ys[0] - py_) / step, 0, size - 1), np.clip((px_ - xs[0]) / step, 0, size - 1)], order=1, mode='nearest')
        for mesh, mat, x, y, z, sx, sy, sz, yaw, pitch, roll in villages.parts(e, float(zz.min())):
            groups.setdefault((mesh, mat), []).append(((x - x0) * 100 + offset_cm, (ys[0] - y) * 100 + offset_cm, z * 100, sx, sy, sz,
                                                        -np.degrees(yaw), np.degrees(pitch), np.degrees(roll)))
    # Edifici veri (tools/models/buildings.py): un modello per tipo, forma e stato, scalato alle dimensioni dell'edificio.
    dims_path = '/media/randolph/Data/Melchior-dati/modelli/edifici/dimensioni.json'
    model_rows = {}
    if os.path.exists(dims_path):
        dims = json.load(open(dims_path))
        by_kind = {}
        for mname, d in dims.items():
            by_kind.setdefault(d['tipo'], []).append(mname)
        for i, e in enumerate(blds):
            names = by_kind.get(e['tipo'])
            if not names:
                continue
            st = e['stato']
            cands = [n for n in names if n.endswith('_' + st)] or [n for n in names if n.endswith('_intatto')]
            if e['tipo'] == 'condominio':
                cands = [n for n in cands if ('_9_' in n) == (e['h'] > 20)] or cands
            mname = cands[int(abs(e['x'] * 7.3 + e['y'] * 3.1)) % len(cands)]      # forma stabile per edificio
            d = dims[mname]
            cs, sn = np.cos(e['yaw']), np.sin(e['yaw'])
            px_ = np.array([e['x']] + [e['x'] + a * cs * e['l'] / 2 - b * sn * e['w'] / 2 for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
            py_ = np.array([e['y']] + [e['y'] + a * sn * e['l'] / 2 + b * cs * e['w'] / 2 for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))])
            zz = ndimage.map_coordinates(h, [np.clip((ys[0] - py_) / step, 0, size - 1), np.clip((px_ - xs[0]) / step, 0, size - 1)], order=1, mode='nearest')
            model_rows.setdefault(mname, []).append(((e['x'] - x0) * 100 + offset_cm, (ys[0] - e['y']) * 100 + offset_cm, float(zz.min()) * 100,
                                                     e['l'] / d['l'], e['w'] / d['w'], e['h'] / d['h'], -np.degrees(e['yaw'])))
    model_files = []
    for mname, rows_ in sorted(model_rows.items()):
        fname = f'{name}_ed_{mname}.csv'
        np.savetxt(f'{out}/{fname}', np.array(rows_), fmt=['%.0f', '%.0f', '%.0f', '%.3f', '%.3f', '%.3f', '%.1f'], delimiter=',')
        model_files.append({'file': fname, 'modello': mname, 'edifici': len(rows_)})
    bld_files = []
    for (mesh, mat), rows_ in sorted(groups.items()):
        fname = f'{name}_edifici_{mesh}_{mat}.csv'
        np.savetxt(f'{out}/{fname}', np.array(rows_), fmt=['%.0f', '%.0f', '%.0f', '%.2f', '%.2f', '%.2f', '%.1f', '%.1f', '%.1f'], delimiter=',')
        bld_files.append({'file': fname, 'forma': mesh, 'materiale': mat, 'parti': len(rows_)})

    # Partenza: punto asciutto e basso (piana o campi) il più vicino possibile al centro.
    dry = np.isin(lc, (30, 40)) & (h < np.percentile(h[::8, ::8], 40))
    rr, cc = np.where(dry[::4, ::4])
    rr, cc = rr * 4, cc * 4
    k = np.argmin((rr - size / 2) ** 2 + (cc - size / 2) ** 2)
    sx, sy = world_cm(cc[k], rr[k])
    start = {'x_cm': float(sx), 'y_cm': float(sy), 'z_cm': float(h[rr[k], cc[k]] * 100 + 150)}
    meta = {'nome': name, 'vertici': size, 'passo_m': step, 'quad_sezione': sq, 'spostamento_cm': offset_cm,
            'origine_mappa_m': [x0, y0 + side], 'quota_min_m': hmin, 'quota_max_m': hmax, 'scala_z': scale_z,
            'quota_attore_cm': hmid * 100.0, 'partenza': start, 'acqua_percento': float(water.mean() * 100),
            'acqua_quota_m': water_level, 'strati': list(layers), 'alberi': int(tx.size), 'alberi_filari': n_belt,
            'pezze_acqua': int(pr.size), 'ponti': len(roads.bridges), 'campate': len(deck_rows),
            'traversine': len(sleeper_rows), 'rotaie': len(rail_rows), 'parti_diga': len(dam_rows),
            'strade_percento': float(roads.surface.mean() * 100), 'edifici': len(blds), 'edifici_csv': bld_files, 'edifici_modelli': model_files,
            'materiali_edifici': villages.MATERIALS, 'colture': f'{name}_colture.png', 'colture_px': cpx,
            'filari_percento': float(belt.mean() * 100), 'carrarecce_percento': float(track.mean() * 100),
            'world_partition': whole}
    json.dump(meta, open(f'{out}/{name}.json', 'w'), indent=1)
    print(json.dumps(meta, indent=1))


if __name__ == '__main__':
    main()
