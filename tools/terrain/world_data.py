"""Dati per il nucleo del mondo (world/): rete stradale e ferroviaria, località con edifici, ponti, linea di contatto.

Legge design/mappa/fronte.json, <dati>/composto/strade.json (roads.py) e abitati.json (villages.py) e scrive in
world/data/ file CSV piccoli, nel repository (servono al gioco):
- nodi.csv: id, x, y (m della mappa), rete (strada o ferrovia);
- archi.csv: a, b, lunghezza (m), tipo (principale, secondaria, ferrovia), ponte (indice o −1);
- localita.csv: nome, x, y, tipo, parte, nodo stradale più vicino, case intatte, danneggiate, crollate, condomini;
- ponti.csv: indice, x, y, tipo, stato, diga;
- fronte.csv: punti della linea di contatto (m).

I tracciati si infittiscono ogni 20 m e i vertici a meno di 40 m si fondono (incroci, innesti, tratti condivisi); i
tratti senza diramazioni diventano archi di ~250 m.

Uso: python3 -I world_data.py"""
import csv, json, os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '..', '..')
DATA = '/media/randolph/Data/Melchior-dati/terreno/composto'
OUT = os.path.join(ROOT, 'world', 'data')
SPACING = 250.0
SNAP = 40.0


def resample(pts, spacing):
    p = np.asarray(pts, float)
    s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))])
    n = max(2, int(round(s[-1] / spacing)) + 1)
    t = np.linspace(0, s[-1], n)
    return np.column_stack([np.interp(t, s, p[:, 0]), np.interp(t, s, p[:, 1])]), s[-1]


def seg_dist(p, a, b):
    ab = b - a
    t = np.clip(((p - a) @ ab) / max(ab @ ab, 1e-9), 0, 1)
    return float(np.hypot(*(p - (a + t * ab))))


def main():
    os.makedirs(OUT, exist_ok=True)
    front = json.load(open(os.path.join(ROOT, 'design', 'mappa', 'fronte.json')))
    roads = json.load(open(f'{DATA}/strade.json'))
    ab = json.load(open(f'{DATA}/abitati.json'))
    bridges = [(np.array(b['da']), np.array(b['a']), b) for b in roads['ponti']]
    # 1. Tracciati infittiti ogni 20 m; vertici della stessa rete entro SNAP fusi (griglia di hash): incroci e innesti
    #    nei villaggi si saldano anche dove i vertici dei due tracciati non coincidono.
    fine, fnet = [], []
    grid = {}

    def fnode(p, kind):
        gx, gy = int(p[0] // SNAP), int(p[1] // SNAP)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for i_ in grid.get((gx + dx, gy + dy, kind), ()):
                    if np.hypot(*(fine[i_] - p)) < SNAP:
                        return i_
        fine.append(np.asarray(p, float))
        fnet.append(kind)
        grid.setdefault((gx, gy, kind), []).append(len(fine) - 1)
        return len(fine) - 1

    fedges = {}
    for r in roads['tracciati']:
        kind = 'ferrovia' if r['tipo'] == 'ferrovia' else 'strada'
        pts, _ = resample(r['punti'], 20.0)
        ids = [fnode(p, kind) for p in pts]
        for a, b in zip(ids[:-1], ids[1:]):
            if a == b:
                continue
            key = (min(a, b), max(a, b))
            if key not in fedges or (fedges[key] != 'principale' and r['tipo'] == 'principale'):
                fedges[key] = r['tipo']
    fadj = {}
    for (a, b), t in fedges.items():
        fadj.setdefault(a, []).append((b, t))
        fadj.setdefault(b, []).append((a, t))
    # 2. Nodi da tenere: incroci e capolinea (grado ≠ 2), i più vicini alle località, gli estremi dei ponti.
    keep = {i_ for i_, nb in fadj.items() if len(nb) != 2}
    for l in front['localita']:
        p = np.array([l['x'] * 1000.0, l['y'] * 1000.0])
        for kind in ('strada', 'ferrovia'):
            cand = [i_ for i_ in fadj if fnet[i_] == kind]
            if cand:
                keep.add(min(cand, key=lambda i_: np.hypot(*(fine[i_] - p))))
    for da, aa, b in bridges:
        kind = 'ferrovia' if b['tipo'] == 'ferrovia' else 'strada'
        for end in (da, aa):
            cand = [i_ for i_ in fadj if fnet[i_] == kind]
            keep.add(min(cand, key=lambda i_: np.hypot(*(fine[i_] - end))))
    # 3. Catene fra nodi tenuti, spezzate ogni ~SPACING m: archi con lunghezza, tipo e ponte.
    nodes, net, remap = [], [], {}

    def keep_id(i_):
        if i_ not in remap:
            remap[i_] = len(nodes)
            nodes.append(fine[i_])
            net.append(fnet[i_])
        return remap[i_]

    edges, done = {}, set()

    def emit(a, b, L, t, pts):
        mid = np.mean(pts, axis=0)
        bridge = -1
        for k, (da, aa, bb) in enumerate(bridges):
            if (bb['tipo'] == 'ferrovia') == (t == 'ferrovia') and min(seg_dist(q, da, aa) for q in pts) < 15:
                bridge = k
        key = (min(a, b), max(a, b))
        if a != b and (key not in edges or edges[key][0] > L):
            edges[key] = (L, t, bridge)

    for s0 in list(keep):
        for nxt, t in fadj.get(s0, ()):
            if (s0, nxt) in done:
                continue
            prev, cur, L, pts, start = s0, nxt, 0.0, [fine[s0]], s0
            types = [t]
            while True:
                done.add((prev, cur))
                done.add((cur, prev))
                L += float(np.hypot(*(fine[cur] - fine[prev])))
                pts.append(fine[cur])
                if cur in keep or L >= SPACING:
                    tt = 'principale' if 'principale' in types else types[0]
                    emit(keep_id(start), keep_id(cur), L, tt, pts)
                    if cur in keep:
                        break
                    keep.add(cur)                     # nodo intermedio della catena
                    start, L, pts, types = cur, 0.0, [fine[cur]], []
                nb = [(n, tt2) for n, tt2 in fadj[cur] if n != prev]
                if not nb:
                    break
                prev, (cur, t2) = cur, nb[0]
                types.append(t2)
    with open(f'{OUT}/nodi.csv', 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['id', 'x', 'y', 'rete'])
        for i, (p, k) in enumerate(zip(nodes, net)):
            w.writerow([i, f'{p[0]:.1f}', f'{p[1]:.1f}', k])
    with open(f'{OUT}/archi.csv', 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['a', 'b', 'lunghezza', 'tipo', 'ponte'])
        for (a, b), (L, t, br) in sorted(edges.items()):
            w.writerow([a, b, f'{L:.1f}', t, br])
    with open(f'{OUT}/ponti.csv', 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['indice', 'x', 'y', 'tipo', 'stato', 'diga'])
        for k, (da, aa, b) in enumerate(bridges):
            m = (da + aa) / 2
            w.writerow([k, f'{m[0]:.1f}', f'{m[1]:.1f}', b['tipo'], b['stato'], int(bool(b.get('diga')))])
    # Località: nodo stradale più vicino e conteggio degli edifici per tipo e stato.
    road_ids = [i for i, k in enumerate(net) if k == 'strada']
    with open(f'{OUT}/localita.csv', 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['nome', 'x', 'y', 'tipo', 'parte', 'nodo', 'nodo_ferrovia', 'case_intatte', 'case_danneggiate', 'case_crollate', 'condomini', 'nota'])
        for l in front['localita']:
            p = np.array([l['x'] * 1000.0, l['y'] * 1000.0])
            nid = min(road_ids, key=lambda i: np.hypot(*(nodes[i] - p)))
            rail_ids = [i for i, k in enumerate(net) if k == 'ferrovia']
            rid = min(rail_ids, key=lambda i: np.hypot(*(nodes[i] - p)))
            rid = rid if np.hypot(*(nodes[rid] - p)) < 600 else -1     # stazione solo se la ferrovia passa vicino
            mine = [e for e in ab['edifici'] if e['luogo'] == l['nome']]
            cnt = lambda st: sum(1 for e in mine if e['tipo'] == 'casa' and e['stato'] == st)
            blocks = sum(1 for e in mine if e['tipo'] == 'condominio' and e['stato'] != 'crollato')
            w.writerow([l['nome'], f'{p[0]:.0f}', f'{p[1]:.0f}', l['tipo'], l['parte'], nid, rid, cnt('intatto'), cnt('danneggiato'), cnt('crollato'),
                        blocks, l.get('nota', '')])
    with open(f'{OUT}/fronte.csv', 'w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['x', 'y'])
        for x, y in front['linea_contatto']:
            w.writerow([f'{x * 1000:.0f}', f'{y * 1000:.0f}'])
    print(f'{len(nodes)} nodi ({net.count("ferrovia")} ferroviari), {len(edges)} archi, {len(front["localita"])} località, {len(bridges)} ponti')


if __name__ == '__main__':
    main()
