"""Strade e ferrovie sul terreno esportato: rilevato raccordato, superfici per gli strati del materiale e ponti.

Legge <dati>/composto/strade.json (roads.py). Per ogni tracciato si campiona il terreno lungo l'asse, si smussa il
profilo (60 m per le strade, 300 m per la ferrovia) e lo si stende in piano trasversalmente, raccordandolo al terreno
sulle banchine; sotto le campate dei ponti il terreno resta com'è. Una trasformata di distanza dà, per ogni punto,
la distanza dal tracciato più vicino, il suo tipo e la quota del rilevato."""
import json
import numpy as np
from scipy import ndimage

ROADS = '/media/randolph/Data/Melchior-dati/terreno/composto/strade.json'
KIND_ID = {'principale': 1, 'secondaria': 2, 'ferrovia': 3}
SMOOTH_M = {'principale': 60.0, 'secondaria': 60.0, 'ferrovia': 300.0}


class Result:
    pass


def _family(kind):
    return 'ferrovia' if kind == 'ferrovia' else 'strada'


def _dense(pts, spacing):
    p = np.asarray(pts, float)
    s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))])
    t = np.arange(0, s[-1], spacing)
    return np.column_stack([np.interp(t, s, p[:, 0]), np.interp(t, s, p[:, 1])])


def _seg_dist(p, a, b):
    ab = b - a
    t = np.clip(((p - a) @ ab) / max(ab @ ab, 1e-9), 0, 1)
    return np.hypot(*(p - (a + t[:, None] * ab)).T)


def apply(h, xs, ys, step, extra=()):
    """h: quote (m) sulla griglia di colonne xs e righe ys (m della mappa, righe da nord); viene modificata. Restituisce
    distanza dal tracciato, tipo, superficie e ponti di questo riquadro."""
    data = json.load(open(ROADS))
    kinds = data['tipi']
    n_r, n_c = h.shape
    x0, ytop = xs[0], ys[0]
    road_z = np.full(h.shape, np.nan, np.float32)
    road_k = np.zeros(h.shape, np.int8)
    bridges = []
    for b in data['ponti']:
        bridges.append({**b, 'da': np.array(b['da']), 'a': np.array(b['a']), 'z': []})
    coords = lambda P: ((ytop - P[:, 1]) / step, (P[:, 0] - x0) / step)   # righe, colonne frazionarie
    for r in list(data['tracciati']) + list(extra):   # extra: vie degli abitati (villages.py), come strade secondarie
        P = _dense(r['punti'], step / 2)
        rows, cols = coords(P)
        inside = (rows > -50) & (rows < n_r + 50) & (cols > -50) & (cols < n_c + 50)
        if not inside.any():
            continue
        z = ndimage.map_coordinates(h, [np.clip(rows, 0, n_r - 1), np.clip(cols, 0, n_c - 1)], order=1, mode='nearest')
        # Campate dei ponti: fuori dal rilevato; la quota si interpola fra le spalle prima di smussare.
        on_bridge = np.zeros(len(P), bool)
        for b in bridges:
            if _family(b['tipo']) == _family(r['tipo']):
                on_bridge |= _seg_dist(P, b['da'], b['a']) < 12.0
        if on_bridge.any():
            idx = np.arange(len(P))
            z = np.where(on_bridge, np.interp(idx, idx[~on_bridge], z[~on_bridge]) if (~on_bridge).any() else z, z)
        w = max(1, int(SMOOTH_M[r['tipo']] / (step / 2)))
        zs = ndimage.uniform_filter1d(z, w, mode='nearest')
        for b in bridges:
            if _family(b['tipo']) == _family(r['tipo']):
                for end in ('da', 'a'):
                    d = np.hypot(*(P - b[end]).T)
                    i = int(np.argmin(d))
                    if d[i] < 15.0:
                        b['z'].append((end, float(zs[i])))
        ri, ci = np.rint(rows).astype(int), np.rint(cols).astype(int)
        ok = inside & ~on_bridge & (ri >= 0) & (ri < n_r) & (ci >= 0) & (ci < n_c)
        # Le strade principali prevalgono sulle secondarie dove si sovrappongono; le ferrovie hanno un tracciato proprio.
        k = KIND_ID[r['tipo']]
        cur = road_k[ri[ok], ci[ok]]
        take = (cur == 0) | (k < cur)
        road_z[ri[ok][take], ci[ok][take]] = zs[ok][take]
        road_k[ri[ok][take], ci[ok][take]] = k
    res = Result()
    if not (road_k > 0).any():
        res.dist = np.full(h.shape, np.inf, np.float32)
        res.kind = road_k
        res.surface = np.zeros(h.shape, bool)
        res.clear = np.zeros(h.shape, bool)
        res.bridges = []
        return res
    dist, (ir, ic) = ndimage.distance_transform_edt(road_k == 0, sampling=step, return_indices=True)
    dist = dist.astype(np.float32)
    kind = road_k[ir, ic]
    zr = road_z[ir, ic]
    del ir, ic
    half = np.zeros(h.shape, np.float32)
    shoulder = np.zeros(h.shape, np.float32)
    for name, kid in KIND_ID.items():
        m = kind == kid
        half[m] = kinds[name]['larghezza'] / 2
        shoulder[m] = kinds[name]['banchina']
    t = np.clip((dist - half) / np.maximum(shoulder, 1e-3), 0, 1)
    wgt = np.where(dist <= half, 1.0, 1 - t * t * (3 - 2 * t)).astype(np.float32)
    wgt[kind == 0] = 0
    h += wgt * (np.nan_to_num(zr) - h)
    res.dist, res.kind = dist, kind
    res.surface = dist <= half                                # carreggiata, binari e massicciata
    res.clear = dist <= half + 0.5 * shoulder + 2.0           # niente alberi né filari
    # Ponti dentro questo riquadro: spalle alla quota del rilevato.
    res.bridges = []
    for b in bridges:
        mid = (b['da'] + b['a']) / 2
        if not (xs[0] - 100 <= mid[0] <= xs[-1] + 100 and ys[-1] - 100 <= mid[1] <= ys[0] + 100):
            continue
        zz = dict(b['z'])
        if 'da' not in zz or 'a' not in zz:
            rr, cc = coords(np.vstack([b['da'], b['a']]))
            zh = ndimage.map_coordinates(h, [np.clip(rr, 0, n_r - 1), np.clip(cc, 0, n_c - 1)], order=1, mode='nearest')
            zz = {'da': float(zh[0]), 'a': float(zh[1])}
        res.bridges.append({'tipo': b['tipo'], 'stato': b['stato'], 'diga': b.get('diga', False), 'da': b['da'], 'a': b['a'], 'z_da': zz['da'], 'z_a': zz['a'],
                            'larghezza': kinds[b['tipo']]['larghezza'] + (1.0 if b['tipo'] == 'ferrovia' else 2.0)})
    return res


def bridge_parts(b, water_level):
    """Impalcato e pile di un ponte, in m della mappa: liste di (x, y, z, lunghezza, larghezza, spessore, direzione in
    radianti) e (x, y, z_base, altezza); con la diga, pile massicce e paratoie come scatole (terza lista). Distrutto: manca
    la parte centrale; danneggiato: manca una campata, e con la diga anche la sua paratoia (il varco)."""
    a, c = b['da'], b['a']
    L = float(np.hypot(*(c - a)))
    u = (c - a) / max(L, 1e-6)
    ang = float(np.arctan2(u[1], u[0]))
    span = 40.0
    nspan = max(1, int(round(L / span)))
    edges = np.linspace(0, L, nspan + 1)
    missing = set()
    if b['stato'] == 'distrutto':
        missing = {i for i in range(nspan) if 0.25 * nspan <= i < 0.75 * nspan} or {nspan // 2}
    elif b['stato'] == 'danneggiato':
        missing = {int(0.6 * nspan)} if nspan > 1 else set()
    deck, piers, dam = [], [], []
    base = water_level - 4.0
    nrm = np.array([-u[1], u[0]])
    for i in range(nspan):
        if b.get('diga') and i not in missing:
            # Paratoia fra due pile, 6 m a monte dell'asse della strada.
            s0, s1 = edges[i] + 3.0, edges[i + 1] - 3.0
            m = a + u * (s0 + s1) / 2 + nrm * 6.0
            top = water_level + 1.5
            dam.append((m[0], m[1], (base + top) / 2, s1 - s0, 1.5, top - base, ang))
        if i in missing:
            continue
        s0, s1 = edges[i], edges[i + 1]
        m = a + u * (s0 + s1) / 2
        z = b['z_da'] + (b['z_a'] - b['z_da']) * ((s0 + s1) / 2 / L) + 0.6
        deck.append((m[0], m[1], z, s1 - s0 + 0.3, b['larghezza'], 1.2, ang))
    for s in edges[1:-1]:
        p = a + u * s
        z = b['z_da'] + (b['z_a'] - b['z_da']) * (s / L)
        if b.get('diga'):
            # Pila della diga: 6 m lungo l'asse, larga quanto l'impalcato più la paratoia a monte.
            c = p + nrm * 3.0
            dam.append((c[0], c[1], (base + z) / 2, 6.0, b['larghezza'] + 14.0, max(2.0, z - base), ang))
        else:
            piers.append((p[0], p[1], base, max(2.0, z - base)))
    return deck, piers, dam


def deck_top(b, water_level):
    # Campate presenti di un ponte: inizio e fine (m della mappa) e quota del piano superiore.
    out = []
    for x, y, z, L, W, T, ang in bridge_parts(b, water_level)[0]:
        u = np.array([np.cos(ang), np.sin(ang)])
        c = np.array([x, y])
        out.append((c - u * L / 2, c + u * L / 2, z + T / 2))
    return out
