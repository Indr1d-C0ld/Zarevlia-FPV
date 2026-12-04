"""Villaggi, città e installazioni di Zarevlia, dalle località di design/mappa/fronte.json e dalle strade di roads.py.

- Villaggi (tipo "villaggio" e "nodo"): pianta lineare della steppa. La strada che li attraversa è la via principale; da
  essa partono vie laterali quasi perpendicolari. Case basse a falde su lotti di ~25 m lungo le vie, una chiesa vicino al
  centro e, al margine, l'azienda agricola collettiva con stalle e silos.
- Città ("citta"): griglia di vie orientata sulla strada principale, isolati di ~150 m con condomini prefabbricati di 5 e
  9 piani, case private all'esterno; a Kostenhorod una zona industriale con capannoni e ciminiere.
- Installazioni dell'Unione ("base"): capannoni e hangar raccolti attorno al punto, lungo una via d'accesso.

Lo stato di ogni edificio dipende dalla distanza dalla linea di contatto (solo aspetto: tetto mancante, crollato). Tutto
è deterministico dal seme e dai dati.

Uso: python3 -I villages.py   → <dati>/composto/abitati.json e abitati.png (anteprima di alcuni abitati)"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

DATA = '/media/randolph/Data/Melchior-dati/terreno/composto'
FRONT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'design', 'mappa', 'fronte.json')
SIZE = 32000.0
SEED = 4417

WALLS = ['Intonaco_bianco', 'Intonaco_ocra', 'Mattone']
ROOFS = ['Tetto_grigio', 'Tetto_rosso']


class Terrain:
    def __init__(self):
        self.h = np.load(f'{DATA}/altezze_10m.npy')
        self.lc = np.load(f'{DATA}/copertura_10m.npy')
        gy, gx = np.gradient(self.h, 10.0)
        self.slope = np.hypot(gx, gy)
        self.n = self.h.shape[0]

    def cell(self, x, y):
        r = np.clip(((SIZE - np.asarray(y)) / 10.0).astype(int), 0, self.n - 1)
        c = np.clip((np.asarray(x) / 10.0).astype(int), 0, self.n - 1)
        return r, c

    def buildable(self, x, y, max_slope=0.12):
        r, c = self.cell(x, y)
        inside = (np.asarray(x) > 20) & (np.asarray(x) < SIZE - 20) & (np.asarray(y) > 20) & (np.asarray(y) < SIZE - 20)
        return inside & (self.lc[r, c] != 80) & ~np.isin(self.lc[r, c], (90, 95)) & (self.slope[r, c] < max_slope)


class Grid:
    """Indice spaziale per evitare sovrapposizioni fra edifici e con le strade."""
    def __init__(self, cell=30.0):
        self.cell, self.items = cell, {}

    def _k(self, x, y):
        return int(x // self.cell), int(y // self.cell)

    def add(self, x, y, r):
        self.items.setdefault(self._k(x, y), []).append((x, y, r))

    def free(self, x, y, r):
        kx, ky = self._k(x, y)
        for i in range(kx - 2, kx + 3):
            for j in range(ky - 2, ky + 3):
                for (a, b, q) in self.items.get((i, j), ()):
                    if np.hypot(a - x, b - y) < r + q:
                        return False
        return True


def footprint_circles(x, y, l, w, yaw, margin=2.0):
    """Ingombro di un edificio come catena di cerchi lungo l'asse (un cerchio solo non va per gli edifici lunghi)."""
    a, b = max(l, w), min(l, w)
    ang = yaw if l >= w else yaw + np.pi / 2
    n = max(1, int(round(a / b)))
    r = 0.5 * np.hypot(a / n, b) + margin
    return [(x + np.cos(ang) * (k + 0.5 - n / 2) * a / n, y + np.sin(ang) * (k + 0.5 - n / 2) * a / n, r) for k in range(n)]


def polyline_points(p, spacing):
    p = np.asarray(p, float)
    s = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))])
    t = np.arange(0, s[-1] + 1e-6, spacing)
    xy = np.column_stack([np.interp(t, s, p[:, 0]), np.interp(t, s, p[:, 1])])
    d = np.gradient(xy, axis=0)
    d /= np.maximum(np.hypot(*d.T), 1e-9)[:, None]
    return xy, d


def dist_to_polyline(pts, line):
    line = np.asarray(line, float)
    best = np.full(len(pts), np.inf)
    for a, b in zip(line[:-1], line[1:]):
        ab = b - a
        t = np.clip(((pts - a) @ ab) / max(ab @ ab, 1e-9), 0, 1)
        best = np.minimum(best, np.hypot(*(pts - (a + t[:, None] * ab)).T))
    return best


def state_for(rng, d_front, abandoned):
    """Stato dell'edificio dalla distanza dalla linea di contatto (m): intatto, danneggiato (tetto) o crollato."""
    if abandoned:
        p_ruin, p_dmg = 0.75, 0.2
    elif d_front < 1500:
        p_ruin, p_dmg = 0.45, 0.35
    elif d_front < 4000:
        p_ruin, p_dmg = 0.12, 0.3
    elif d_front < 8000:
        p_ruin, p_dmg = 0.02, 0.08
    else:
        p_ruin, p_dmg = 0.0, 0.02
    u = rng.random()
    return 'crollato' if u < p_ruin else ('danneggiato' if u < p_ruin + p_dmg else 'intatto')


class Builder:
    def __init__(self, terrain, roads, front):
        self.t = terrain
        self.rng = np.random.default_rng(SEED)
        self.grid = Grid()
        self.buildings, self.streets = [], []
        self.loc = np.array(front['linea_contatto']) * 1000.0
        self.road_lines = [np.array(r['punti']) for r in roads['tracciati'] if r['tipo'] != 'ferrovia']
        self.rail_lines = [np.array(r['punti']) for r in roads['tracciati'] if r['tipo'] == 'ferrovia']
        # Le carreggiate e i binari esistenti occupano spazio: niente edifici sopra.
        for lines, r in ((self.road_lines, 6.0), (self.rail_lines, 12.0)):
            for line in lines:
                xy, _ = polyline_points(line, 10.0)
                for x, y in xy:
                    self.grid.add(x, y, r)

    def d_front(self, x, y):
        return float(dist_to_polyline(np.array([[x, y]]), self.loc)[0])

    def fits(self, x, y, l, w, yaw):
        circ = footprint_circles(x, y, l, w, yaw)
        cx, cy = np.array([c[0] for c in circ]), np.array([c[1] for c in circ])
        return bool(self.t.buildable(cx, cy).all()) and all(self.grid.free(*c) for c in circ)

    def add(self, place, kind, x, y, l, w, h, yaw, roof='falde', walls=None, roofm=None, abandoned=False, radius=None):
        if not self.fits(x, y, l, w, yaw):
            return False
        for c in footprint_circles(x, y, l, w, yaw):
            self.grid.add(*c)
        st = state_for(self.rng, self.d_front(x, y), abandoned)
        self.buildings.append({'luogo': place, 'tipo': kind, 'x': round(float(x), 1), 'y': round(float(y), 1), 'l': round(float(l), 1),
                               'w': round(float(w), 1), 'h': round(float(h), 1), 'yaw': round(float(yaw), 4), 'tetto': roof,
                               'muri': walls or WALLS[self.rng.integers(len(WALLS))], 'manto': roofm or ROOFS[self.rng.integers(len(ROOFS))],
                               'stato': st})
        return True

    def main_street(self, cx, cy, radius):
        """Il tratto della strada più vicina che passa entro il raggio: la via principale dell'abitato."""
        best, bd = None, np.inf
        for line in self.road_lines:
            xy, d = polyline_points(line, 10.0)
            dist = np.hypot(xy[:, 0] - cx, xy[:, 1] - cy)
            i = int(np.argmin(dist))
            if dist[i] < bd:
                bd, best = dist[i], (xy, d, dist)
        if best is None or bd > 400:
            ang = self.rng.uniform(0, np.pi)
            s = np.arange(-radius, radius, 10.0)
            xy = np.column_stack([cx + s * np.cos(ang), cy + s * np.sin(ang)])
            d = np.tile([np.cos(ang), np.sin(ang)], (len(s), 1))
            self.streets.append({'punti': xy[::5].round(1).tolist()})
            return xy, d
        xy, d, dist = best
        keep = dist < radius
        return xy[keep], d[keep]

    def houses_along(self, place, xy, d, abandoned, offset=10.0, pitch=(22, 30), p_fill=0.85):
        s = 0.0
        acc = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(xy, axis=0).T))])
        while s < acc[-1]:
            i = int(np.searchsorted(acc, s))
            i = min(i, len(xy) - 1)
            p, u = xy[i], d[i]
            nrm = np.array([-u[1], u[0]])
            for side in (-1, 1):
                if self.rng.random() > p_fill:
                    continue
                l, w = self.rng.uniform(8, 12), self.rng.uniform(7, 9)
                c = p + nrm * side * (offset + w / 2 + self.rng.uniform(0, 3))
                self.add(place, 'casa', c[0], c[1], l, w, self.rng.uniform(3.2, 4.2), np.arctan2(u[1], u[0]) + self.rng.normal(0, 0.04),
                         abandoned=abandoned)
            s += self.rng.uniform(*pitch)

    def church(self, place, xy, d, cx, cy, abandoned):
        i = int(np.argmin(np.hypot(xy[:, 0] - cx, xy[:, 1] - cy)))
        u = d[i]
        nrm = np.array([-u[1], u[0]])
        yaw = np.arctan2(u[1], u[0])
        for shift in (0, 40, -40, 80, -80):
            j = int(np.clip(i + shift // 10, 0, len(xy) - 1))
            for side in (1, -1):
                c = xy[j] + nrm * side * 26
                tower = c + u * 13
                if self.fits(tower[0], tower[1], 6, 6, yaw) and self.add(place, 'chiesa', c[0], c[1], 20, 12, 9, yaw, walls='Intonaco_bianco',
                                                                       roofm='Tetto_grigio', abandoned=abandoned):
                    # Il campanile fa parte della chiesa: stesso stato, nessun controllo d'ingombro contro di essa.
                    self.buildings.append({**self.buildings[-1], 'tipo': 'campanile', 'x': round(float(tower[0]), 1),
                                           'y': round(float(tower[1]), 1), 'l': 6.0, 'w': 6.0, 'h': 24.0, 'tetto': 'cupola'})
                    return

    def farm(self, place, candidates, yaw, abandoned):
        """Azienda agricola collettiva: quattro stalle parallele e due silos, nel primo punto dove ne entrano almeno tre."""
        fy = yaw + np.pi / 2
        step = np.array([np.cos(fy), np.sin(fy)])
        u = np.array([np.cos(yaw), np.sin(yaw)])
        for end in candidates:
            sheds = [end + step * (k - 1.5) * 24 for k in range(4)]
            if sum(self.fits(c[0], c[1], 60, 12, yaw) for c in sheds) < 3:
                continue
            for c in sheds:
                self.add(place, 'stalla', c[0], c[1], 60, 12, 5.5, yaw, walls='Mattone', roofm='Tetto_grigio', abandoned=abandoned)
            for k in range(2):
                c = end + u * 42 + step * (k * 12 - 6)
                self.add(place, 'silos', c[0], c[1], 6, 6, 16, 0.0, roof='piano', walls='Cemento', roofm='Cemento')
            return

    def village(self, place, cx, cy, radius, abandoned):
        xy, d = self.main_street(cx, cy, radius)
        if len(xy) < 2:
            return
        self.church(place, xy, d, cx, cy, abandoned)
        self.houses_along(place, xy, d, abandoned)
        side_ends = []
        # Vie laterali: quasi perpendicolari, ogni 150–300 m, finché il terreno lo permette.
        acc = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(xy, axis=0).T))])
        s = self.rng.uniform(60, 150)
        while s < acc[-1] - 60:
            i = int(np.searchsorted(acc, s))
            p, u = xy[i], d[i]
            side = self.rng.choice([-1, 1])
            ang = np.arctan2(u[1], u[0]) + side * (np.pi / 2 + self.rng.normal(0, 0.25))
            L = self.rng.uniform(180, 420)
            t = np.arange(0, L, 10.0)
            bend = self.rng.normal(0, 0.0008)
            pts = np.column_stack([p[0] + t * np.cos(ang + bend * t), p[1] + t * np.sin(ang + bend * t)])
            ok = self.t.buildable(pts[:, 0], pts[:, 1], 0.15)
            n = int(np.argmin(ok)) if not ok.all() else len(ok)
            if n >= 8:
                pts = pts[:n]
                self.streets.append({'punti': pts[::3].round(1).tolist() + [pts[-1].round(1).tolist()]})
                dd = np.gradient(pts, axis=0)
                dd /= np.maximum(np.hypot(*dd.T), 1e-9)[:, None]
                self.houses_along(place, pts[2:], dd[2:], abandoned, offset=6.0)
                side_ends.append(pts[-1] + dd[-1] * 90)
            s += self.rng.uniform(150, 300)
        yaw = float(np.arctan2(d[len(d) // 2][1], d[len(d) // 2][0]))
        nrm = np.array([-np.sin(yaw), np.cos(yaw)])
        cands = [xy[-1] + d[-1] * 130, xy[0] - d[0] * 130] + side_ends + [xy[len(xy) // 2] + nrm * sg * 250 for sg in (1, -1)]
        self.farm(place, cands, yaw, abandoned or self.rng.random() < 0.3)   # molte aziende collettive sono in disuso

    def city(self, place, cx, cy, radius, industrial):
        xy, d = self.main_street(cx, cy, radius)
        i = int(np.argmin(np.hypot(xy[:, 0] - cx, xy[:, 1] - cy))) if len(xy) else 0
        u = d[i] if len(xy) else np.array([1.0, 0.0])
        nrm = np.array([-u[1], u[0]])
        yaw = np.arctan2(u[1], u[0])
        block = 150.0
        k = int(radius // block)
        for a in range(-k, k + 1):                     # vie della griglia
            for direction, other in ((u, nrm), (nrm, u)):
                p0 = np.array([cx, cy]) + other * a * block - direction * radius
                pts = p0 + np.outer(np.arange(0, 2 * radius, 10.0), direction)
                pts = pts[np.hypot(pts[:, 0] - cx, pts[:, 1] - cy) < radius]
                ok = self.t.buildable(pts[:, 0], pts[:, 1], 0.15) if len(pts) else []
                if len(pts) > 8 and np.mean(ok) > 0.6:
                    self.streets.append({'punti': pts[::4].round(1).tolist()})
        for a in range(-k, k):
            for b in range(-k, k):
                c0 = np.array([cx, cy]) + u * (a + 0.5) * block + nrm * (b + 0.5) * block
                r = np.hypot(c0[0] - cx, c0[1] - cy)
                if r > radius:
                    continue
                if industrial and np.dot(c0 - np.array([cx, cy]), nrm) > radius * 0.35:
                    # Zona industriale: capannoni e ciminiere.
                    for j in range(2):
                        c = c0 + u * (j - 0.5) * 60
                        self.add(place, 'capannone', c[0], c[1], 70, 28, 12, yaw, roof='piano', walls='Cemento', roofm='Tetto_grigio', radius=40)
                    if self.rng.random() < 0.35:
                        self.add(place, 'ciminiera', *(c0 + nrm * 50), 4, 4, 55, 0.0, roof='piano', walls='Mattone', roofm='Mattone')
                elif r < radius * 0.7:
                    # Condomini prefabbricati: due o tre per isolato, di 5 o 9 piani.
                    floors = 9 if self.rng.random() < 0.3 else 5
                    for j in range(self.rng.integers(2, 4)):
                        off = (j - 1) * 42
                        c = c0 + nrm * off
                        self.add(place, 'condominio', c[0], c[1], 60, 12, floors * 3.0 + 1.0, yaw, roof='piano', walls='Pannelli', roofm='Tetto_grigio',
                                 radius=30)
                else:
                    # Settore privato: case basse sui lati dell'isolato.
                    for j in range(5):
                        for side in (-1, 1):
                            c = c0 + u * (j - 2) * 26 + nrm * side * 45
                            self.add(place, 'casa', c[0], c[1], 10, 8, 3.8, yaw + np.pi / 2)

    def base(self, place, cx, cy):
        """Installazione: il posto e l'orientamento, entro 1 km dal punto, dove entrano più capannoni."""
        layout = [(i, side) for i in range(-2, 3) for side in (-1, 1)]
        best = None
        for ox in np.arange(-1000, 1001, 200):
            for oy in np.arange(-1000, 1001, 200):
                for ang in np.radians([0, 45, 90, 135]):
                    u, nrm = np.array([np.cos(ang), np.sin(ang)]), np.array([-np.sin(ang), np.cos(ang)])
                    c0 = np.array([cx + ox, cy + oy])
                    score = sum(self.fits(*(c0 + u * i * 55 + nrm * side * 30), 40, 24, ang) for i, side in layout)
                    score -= np.hypot(ox, oy) / 2000.0          # a parità, più vicino al punto della carta
                    if best is None or score > best[0]:
                        best = (score, c0, ang)
        _, c0, ang = best
        u, nrm = np.array([np.cos(ang), np.sin(ang)]), np.array([-np.sin(ang), np.cos(ang)])
        pts = c0 + np.outer(np.arange(-170, 171, 10.0), u)
        self.streets.append({'punti': pts[::3].round(1).tolist()})
        for i, side in layout:
            c = c0 + u * i * 55 + nrm * side * 30
            big = self.rng.random() < 0.3
            self.add(place, 'hangar' if big else 'capannone', c[0], c[1], 40 if big else 30, 24 if big else 14, 9 if big else 6, ang,
                     roof='piano', walls='Lamiera', roofm='Lamiera')


MATERIALS = {   # colori lineari dei materiali degli edifici (provvisori, senza texture)
    'Intonaco_bianco': (0.62, 0.60, 0.55), 'Intonaco_ocra': (0.50, 0.40, 0.22), 'Mattone': (0.30, 0.13, 0.08), 'Pannelli': (0.45, 0.45, 0.42),
    'Cemento': (0.30, 0.29, 0.27), 'Lamiera': (0.28, 0.31, 0.26), 'Tetto_grigio': (0.20, 0.20, 0.21), 'Tetto_rosso': (0.28, 0.08, 0.05),
    'Macerie': (0.20, 0.18, 0.16),
}


def parts(b, base_z):
    """Parti di un edificio per Unreal: (forma, materiale, x, y, z, sx, sy, sz, yaw, pitch, roll), in m e radianti della
    mappa. Le forme di base misurano 1 m con l'origine al centro. I muri affondano di 1 m nel terreno."""
    x, y, l, w, h, yaw = b['x'], b['y'], b['l'], b['w'], b['h'], b['yaw']
    st, out = b['stato'], []
    sink = 1.0
    if b['tipo'] in ('silos', 'ciminiera'):
        hh = h * (0.4 if st == 'crollato' else 1.0)
        out.append(('Cylinder', b['muri'], x, y, base_z - sink + (hh + sink) / 2, l, w, hh + sink, 0.0, 0.0, 0.0))
        return out
    wall_h = h * (0.35 if st == 'crollato' else 1.0)
    out.append(('Cube', b['muri'], x, y, base_z - sink + (wall_h + sink) / 2, l, w, wall_h + sink, yaw, 0.0, 0.0))
    top = base_z + wall_h
    if st == 'crollato':
        out.append(('Cube', 'Macerie', x, y, base_z + 0.4, l * 1.15, w * 1.2, 1.6, yaw + 0.05, 0.0, 0.0))
    elif st == 'intatto' or (st == 'danneggiato' and b['tipo'] in ('condominio', 'capannone', 'hangar')):
        if b['tetto'] == 'falde':
            s = (w + 0.8) / np.sqrt(2)           # falde a 45°, gronda di 40 cm
            out.append(('Cube', b['manto'], x, y, top, l + 0.6, s, s, yaw, 0.0, np.pi / 4))
        elif b['tetto'] == 'cupola':
            out.append(('Sphere', b['manto'], x, y, top + 1.0, l * 0.9, w * 0.9, 4.0, 0.0, 0.0, 0.0))
        else:
            out.append(('Cube', b['manto'], x, y, top + 0.25, l + 0.4, w + 0.4, 0.5, yaw, 0.0, 0.0))
    return out


def main():
    front = json.load(open(FRONT))
    roads = json.load(open(f'{DATA}/strade.json'))
    b = Builder(Terrain(), roads, front)
    for l in front['localita']:
        x, y = l['x'] * 1000.0, l['y'] * 1000.0
        aband = 'abbandonat' in l.get('nota', '')
        n0 = len(b.buildings)
        if l['tipo'] == 'citta':
            b.city(l['nome'], x, y, 1500.0 if l['nome'] == 'Kostenhorod' else 1300.0, industrial=l['nome'] == 'Kostenhorod')
        elif l['tipo'] == 'base':
            b.base(l['nome'], x, y)
        else:
            b.village(l['nome'], x, y, 900.0 if l['tipo'] == 'villaggio' else 700.0, aband)
        st = [e['stato'] for e in b.buildings[n0:]]
        print(f"{l['nome']}: {len(st)} edifici ({st.count('crollato')} crollati, {st.count('danneggiato')} danneggiati)")
    json.dump({'edifici': b.buildings, 'vie': b.streets}, open(f'{DATA}/abitati.json', 'w'))
    print(f'totale {len(b.buildings)} edifici, {len(b.streets)} vie')


if __name__ == '__main__':
    main()
