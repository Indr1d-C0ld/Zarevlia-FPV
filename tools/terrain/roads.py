"""Tracciati di strade e ferrovie sul terreno di Zarevlia, dai punti di design/mappa/fronte.json.

Ogni tratto fra due punti consecutivi segue il percorso di costo minimo su una griglia di 20 m (Dijkstra di scipy): il
costo per metro cresce con il quadrato della pendenza (strade sopra il ~6%, ferrovie sopra il ~1,5%), nei boschi e nelle
zone umide; la Severlyna si attraversa solo vicino ai ponti, i corsi minori con un sovraccosto (tombini). Le strade
successive hanno uno sconto sui tratti già costruiti, così la rete converge. I percorsi vengono semplificati e smussati.

Uso: python3 -I roads.py   → <dati>/composto/strade.json (polilinee in m della mappa, ponti) e strade.png (anteprima)"""
import json, os, sys
import numpy as np
from scipy.sparse import csr_matrix
from scipy.sparse.csgraph import dijkstra
from scipy import ndimage
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compose import components

DATA = '/media/randolph/Data/Melchior-dati/terreno/composto'
FRONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'design', 'mappa', 'fronte.json')
CELL = 20.0
SIZE = 32000.0
BRIDGE_R = 400.0       # zona del ponte: deve coprire tutta la larghezza del fiume (fino a ~300 m)

# Larghezze (m): carreggiata e banchine raccordate al terreno.
KINDS = {
    'principale': {'larghezza': 7.0, 'banchina': 8.0, 'pendenza': 0.06, 'bosco': 3.0},
    'secondaria': {'larghezza': 5.0, 'banchina': 6.0, 'pendenza': 0.08, 'bosco': 2.0},
    'ferrovia': {'larghezza': 8.0, 'banchina': 10.0, 'pendenza': 0.04, 'bosco': 1.0},   # trincee e rilevati fanno il resto
}


def load():
    h = np.load(f'{DATA}/altezze_10m.npy')
    lc = np.load(f'{DATA}/copertura_10m.npy')
    n = h.shape[0] // 2
    h20 = h[:2 * n, :2 * n].reshape(n, 2, n, 2).mean(axis=(1, 3))
    lc20 = lc[::2, ::2][:n, :n]
    return h20, lc20


def river_mask(lc20):
    """La Severlyna: gli specchi d'acqua connessi oltre 1 km² (il fiume e la sua prosecuzione scavata, che sulla
    griglia di 20 m possono restare separati); gli altri sono corsi minori e stagni."""
    water = lc20 == 80
    lab = components(water)
    sizes = np.bincount(lab.ravel())
    sizes[0] = 0
    big = np.flatnonzero(sizes * CELL * CELL > 1e6)
    return np.isin(lab, big), water


def banks(river):
    """Regioni di terra separate dalla Severlyna (rive, isole), con un'etichetta ciascuna."""
    # Il fiume si allarga di 40 m solo per questo calcolo e le regioni si collegano solo per i lati: così un piccolo
    # varco sulla griglia (fra il fiume e la sua prosecuzione scavata) o un contatto in diagonale non unisce le due rive.
    barrier = ndimage.binary_dilation(river, iterations=2)
    lab, _ = ndimage.label(~barrier)
    return lab


def crosses(a, b, bank, n):
    """Vero se i due punti della carta (km) stanno su rive diverse della Severlyna."""
    def side(p):
        r, c = to_cell(p, n)
        if bank[r, c]:
            return bank[r, c]
        win = bank[max(0, r - 6):r + 7, max(0, c - 6):c + 7]   # punto sulla sponda: la riva più vicina
        vals = win[win > 0]
        return np.bincount(vals).argmax() if vals.size else 0
    return side(a) != side(b)


def cell_cost(h20, lc20, kind, river, water, bridges):
    k = KINDS[kind]
    gy, gx = np.gradient(h20, CELL)
    s = np.hypot(gx, gy)
    c = 1.0 + 2.0 * (s / k['pendenza']) ** 2
    c += np.where(lc20 == 10, k['bosco'], 0.0) + np.where(np.isin(lc20, (90, 95)), 5.0, 0.0)
    c += np.where(water & ~river, 20.0, 0.0)                  # corsi minori: tombino o guado
    n = h20.shape[0]
    yy, xx = np.mgrid[0:n, 0:n]
    near = np.zeros(h20.shape, bool)
    for bx, by in bridges:
        near |= np.hypot((xx + 0.5) * CELL - bx, (SIZE - (yy + 0.5) * CELL) - by) < BRIDGE_R
    # La Severlyna solo nella zona dei ponti, e anche lì con un sovraccosto: l'attraversamento resta corto e dritto.
    c = np.where(river, np.where(near, c + 4.0, 1e4), c)
    return c


def graph(cost):
    n = cost.shape[0]
    idx = np.arange(n * n).reshape(n, n)
    rows, cols, w = [], [], []
    for dr, dc in ((0, 1), (1, 0), (1, 1), (1, -1)):
        a = idx[0:n - dr, max(0, -dc):n - max(0, dc)]
        b = idx[dr:n, max(0, dc):n - max(0, -dc)]
        ca = cost.ravel()[a.ravel()]
        cb = cost.ravel()[b.ravel()]
        wt = 0.5 * (ca + cb) * CELL * np.hypot(dr, dc)
        rows += [a.ravel(), b.ravel()]
        cols += [b.ravel(), a.ravel()]
        w += [wt, wt]
    return csr_matrix((np.concatenate(w), (np.concatenate(rows), np.concatenate(cols))), shape=(n * n, n * n))


def to_cell(p, n):
    x, y = p[0] * 1000.0, p[1] * 1000.0
    return int(np.clip((SIZE - y) / CELL, 0, n - 1)), int(np.clip(x / CELL, 0, n - 1))


def shortest(G, n, a, b):
    s, t = a[0] * n + a[1], b[0] * n + b[1]
    dist, pred = dijkstra(G, indices=s, return_predecessors=True, min_only=False, limit=np.inf)
    path = [t]
    while path[-1] != s and pred[path[-1]] >= 0:
        path.append(pred[path[-1]])
    path.reverse()
    return np.array([(p // n, p % n) for p in path]), dist[t]


def simplify(pts, tol):
    """Douglas–Peucker."""
    if len(pts) < 3:
        return pts
    a, b = pts[0], pts[-1]
    ab = b - a
    L = np.hypot(*ab) or 1.0
    d = np.abs(ab[0] * (pts[:, 1] - a[1]) - ab[1] * (pts[:, 0] - a[0])) / L
    i = int(np.argmax(d))
    if d[i] > tol:
        return np.vstack([simplify(pts[:i + 1], tol)[:-1], simplify(pts[i:], tol)])
    return np.vstack([a, b])


def chaikin(pts, it=3):
    for _ in range(it):
        q = 0.75 * pts[:-1] + 0.25 * pts[1:]
        r = 0.25 * pts[:-1] + 0.75 * pts[1:]
        pts = np.vstack([pts[:1], np.column_stack([q, r]).reshape(-1, 2), pts[-1:]])
    return pts


def main():
    front = json.load(open(FRONT))
    h20, lc20 = load()
    n = h20.shape[0]
    river, water = river_mask(lc20)
    bank = banks(river)
    bridges = [(b['x'] * 1000.0, b['y'] * 1000.0) for b in front['ponti']]
    routes = [('principale' if r['principale'] else 'secondaria', r['punti']) for r in front['strade']]
    routes += [('ferrovia', r['punti']) for r in front['ferrovie']]
    used = {'strada': np.zeros(h20.shape, bool), 'ferrovia': np.zeros(h20.shape, bool)}
    out = []
    for kind, pts in routes:
        fam = 'ferrovia' if kind == 'ferrovia' else 'strada'
        # Due grafi: con le zone dei ponti aperte (solo per i tratti che devono attraversare il fiume) e senza.
        graphs = {}
        for open_ in (True, False):
            cost = cell_cost(h20, lc20, kind, river, water, bridges if open_ else [])
            cost = np.where(used[fam], cost * 0.35, cost)      # sconto sui tratti già costruiti della stessa famiglia
            if fam == 'ferrovia':
                # Accanto alle strade, non sopra: entro ~40 m da una strada la ferrovia paga un sovraccosto, così corre
                # in parallelo e la incrocia solo dove serve (passaggio a livello).
                cost = np.where(ndimage.binary_dilation(used['strada'], iterations=2), cost + 6.0, cost)
            graphs[open_] = graph(cost)
        cells = []
        for a, b in zip(pts[:-1], pts[1:]):
            cross = crosses(a, b, bank, n)
            if cross and np.hypot(b[0] - a[0], b[1] - a[1]) < 0.8:
                # Due spalle di un ponte date a mano: si va dritti, perpendicolari al fiume come le ha scelte il progetto.
                ca, cb = np.array(to_cell(a, n)), np.array(to_cell(b, n))
                k = int(np.abs(cb - ca).max()) + 1
                seg = np.rint(np.linspace(ca, cb, k)).astype(int)
            else:
                seg, _ = shortest(graphs[cross], n, to_cell(a, n), to_cell(b, n))
            cells.append(seg if not cells else seg[1:])
        cells = np.vstack(cells)
        used[fam][cells[:, 0], cells[:, 1]] = True
        xy = np.column_stack([(cells[:, 1] + 0.5) * CELL, SIZE - (cells[:, 0] + 0.5) * CELL])
        xy = chaikin(simplify(xy, CELL * 0.75))
        out.append({'tipo': kind, 'punti': np.round(xy, 1).tolist()})
        print(f'{kind}: {len(cells)} celle, {np.sum(np.hypot(*np.diff(xy, axis=0).T)) / 1000:.1f} km')
    # Ponti: dove un tracciato attraversa la Severlyna (tratti consecutivi in acqua del fiume).
    ponti = []
    for r in out:
        p = np.array(r['punti'])
        dense = np.vstack([np.linspace(a, b, max(2, int(np.hypot(*(b - a)) / 5))) for a, b in zip(p[:-1], p[1:])])
        rr = np.clip(((SIZE - dense[:, 1]) / CELL).astype(int), 0, n - 1)
        cc = np.clip((dense[:, 0] / CELL).astype(int), 0, n - 1)
        inr = river[rr, cc]
        edges = np.flatnonzero(np.diff(inr.astype(int)))
        # Tratti in acqua del fiume: si uniscono quelli separati da meno di 60 m di terra (isole, sponde frastagliate).
        runs = []
        start = None
        for i, w in enumerate(inr):
            if w and start is None:
                start = i
            if not w and start is not None:
                runs.append([start, i])
                start = None
        merged = []
        for a, b in runs:
            if merged and a - merged[-1][1] < 12:
                merged[-1][1] = b
            else:
                merged.append([a, b])
        for a, b in merged:
            if b - a < 8:          # meno di 40 m: un'ansa sfiorata, non un attraversamento
                continue
            pa, pb = dense[max(0, a - 4)], dense[min(len(dense) - 1, b + 4)]   # appoggi oltre le sponde
            ponti.append({'tipo': r['tipo'], 'da': np.round(pa, 1).tolist(), 'a': np.round(pb, 1).tolist()})
    uniq = []
    for p in ponti:
        m = (np.array(p['da']) + np.array(p['a'])) / 2
        if not any(q['tipo'] == p['tipo'] and np.hypot(*(m - (np.array(q['da']) + np.array(q['a'])) / 2)) < 150 for q in uniq):
            uniq.append(p)
    ponti = [p for p in uniq if np.hypot(*(np.array(p['a']) - np.array(p['da']))) > 30]   # via i falsi attraversamenti
    for p in ponti:
        mid = (np.array(p['da']) + np.array(p['a'])) / 2000
        near = min(front['ponti'], key=lambda b: np.hypot(b['x'] - mid[0], b['y'] - mid[1]))
        p['stato'] = 'distrutto' if 'distrutto' in near['nota'] else ('danneggiato' if 'danneggiat' in near['nota'] else 'intatto')
        p['diga'] = p['tipo'] != 'ferrovia' and 'diga' in near['nota']   # la strada corre sulla diga
        p['lunghezza_m'] = round(float(np.hypot(*(np.array(p['a']) - np.array(p['da'])))), 0)
    json.dump({'tipi': KINDS, 'tracciati': out, 'ponti': ponti}, open(f'{DATA}/strade.json', 'w'), indent=1)
    print(f'{len(ponti)} ponti:', [(p['tipo'], p['stato'], p['lunghezza_m']) for p in ponti])


if __name__ == '__main__':
    main()
