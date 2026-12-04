"""Disposizione dei campi della steppa coltivata: appezzamenti, filari frangivento, carrarecce e colture.

La mappa è divisa in distretti (celle di Voronoi di ~7 km) con un orientamento proprio, come i grandi blocchi agrari
della steppa. In ogni distretto i campi sono rettangoli di 0,9–2 km per 0,35–0,75 km; lungo i lati lunghi corrono quasi
sempre filari di alberi larghi 10–22 m, lungo i lati corti carrarecce di ~4 m, e una carrareccia segue anche i confini
dei distretti. Ogni campo ha una coltura estiva.

Tutto dipende solo dalle coordinate della mappa e dal seme: riquadri e mappa intera hanno gli stessi campi.

Uso: python3 -I fields.py   → anteprima della mappa intera in <dati>/composto/campi.png"""
import os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

SEED = 7031
SIZE = 32000.0
DISTRICT = 7000.0       # passo dei semi dei distretti (m)
TRACK_HALF = 2.0        # mezza larghezza delle carrarecce (m)

# Colture estive: nome, probabilità, colore lineare.
CROPS = [
    ('Frumento', 0.30, (0.42, 0.33, 0.12)),   # frumento maturo
    ('Girasole', 0.25, (0.22, 0.22, 0.05)),   # girasole in fiore: foglie scure e capolini gialli
    ('Mais', 0.15, (0.10, 0.18, 0.04)),
    ('Stoppie', 0.15, (0.38, 0.32, 0.18)),    # campo già mietuto
    ('Arato', 0.15, (0.10, 0.075, 0.05)),
]


class Districts:
    def __init__(self, seed=SEED):
        rng = np.random.default_rng(seed)
        n = int(np.ceil(SIZE / DISTRICT)) + 2
        g = (np.arange(n) - 0.5) * DISTRICT
        sx, sy = np.meshgrid(g, g)
        self.sx = (sx + rng.uniform(-0.35, 0.35, sx.shape) * DISTRICT).ravel()
        self.sy = (sy + rng.uniform(-0.35, 0.35, sy.shape) * DISTRICT).ravel()
        k = self.sx.size
        # Orientamento: quasi tutti vicini a una direzione dominante, come i catasti di una stessa regione.
        self.theta = np.radians(rng.normal(12.0, 14.0, k))
        self.u_bounds, self.v_bounds, self.belt_u, self.belt_v, self.width_u, self.width_v, self.crop = [], [], [], [], [], [], []
        probs = np.array([c[1] for c in CROPS])
        for _ in range(k):
            ub = np.cumsum(np.concatenate([[-30000.0], rng.uniform(900, 2000, 70)]))     # lati corti (lungo u)
            vb = np.cumsum(np.concatenate([[-30000.0], rng.uniform(350, 750, 180)]))     # lati lunghi (lungo v)
            self.u_bounds.append(ub)
            self.v_bounds.append(vb)
            self.belt_v.append(rng.random(vb.size) < 0.8)       # filari lungo i lati lunghi: quasi sempre
            self.belt_u.append(rng.random(ub.size) < 0.25)      # lungo i lati corti: a volte
            self.width_v.append(rng.uniform(10, 22, vb.size))
            self.width_u.append(rng.uniform(10, 18, ub.size))
            self.crop.append(rng.choice(len(CROPS), size=(ub.size + 1, vb.size + 1), p=probs / probs.sum()))

    def layout(self, x, y):
        """x, y: matrici di coordinate della mappa (m, y verso nord). Restituisce coltura (int8), filare e carrareccia
        (bool) e la direzione dei lati lunghi dei campi (uint8: 0–255 per 0–180°, in senso antiorario dall'est)."""
        d1 = np.full(x.shape, np.inf, np.float32)
        d2 = np.full(x.shape, np.inf, np.float32)
        dist = np.zeros(x.shape, np.int16)
        # Solo i semi che possono essere il primo o il secondo più vicino per qualche punto del riquadro: quelli la cui
        # distanza minima dal riquadro non supera la seconda più piccola fra le distanze massime.
        x0, x1, y0, y1 = float(x.min()), float(x.max()), float(y.min()), float(y.max())
        near = np.hypot(np.maximum(0, np.maximum(x0 - self.sx, self.sx - x1)), np.maximum(0, np.maximum(y0 - self.sy, self.sy - y1)))
        far = np.hypot(np.maximum(np.abs(self.sx - x0), np.abs(self.sx - x1)), np.maximum(np.abs(self.sy - y0), np.abs(self.sy - y1)))
        for k in np.where(near <= np.sort(far)[1])[0]:
            d = np.hypot(x - self.sx[k], y - self.sy[k]).astype(np.float32)
            closer = d < d1
            d2 = np.where(closer, d1, np.minimum(d2, d))
            d1 = np.where(closer, d, d1)
            dist = np.where(closer, k, dist)
        crop = np.zeros(x.shape, np.int8)
        ang = np.zeros(x.shape, np.uint8)
        belt = np.zeros(x.shape, bool)
        track = (d2 - d1) < 2 * TRACK_HALF          # carrareccia lungo i confini dei distretti
        for k in np.unique(dist):
            m = dist == k
            c, s = np.cos(self.theta[k]), np.sin(self.theta[k])
            px, py = x[m] - self.sx[k], y[m] - self.sy[k]
            u, v = px * c + py * s, -px * s + py * c
            ub, vb = self.u_bounds[k], self.v_bounds[k]
            iu = np.clip(np.searchsorted(ub, u), 1, ub.size - 1)
            iv = np.clip(np.searchsorted(vb, v), 1, vb.size - 1)
            crop[m] = self.crop[k][iu, iv]
            ang[m] = int(round((self.theta[k] % np.pi) / np.pi * 255)) % 256
            # Distanza dal confine più vicino lungo v (lati lunghi) e lungo u (lati corti).
            lo_v, hi_v = v - vb[iv - 1], vb[iv] - v
            jv = np.where(lo_v < hi_v, iv - 1, iv)
            dv = np.minimum(lo_v, hi_v)
            lo_u, hi_u = u - ub[iu - 1], ub[iu] - u
            ju = np.where(lo_u < hi_u, iu - 1, iu)
            du = np.minimum(lo_u, hi_u)
            bv = self.belt_v[k][jv] & (dv < self.width_v[k][jv] / 2)
            bu = self.belt_u[k][ju] & (du < self.width_u[k][ju] / 2)
            # Carrareccia: sui lati corti senza filare, e accanto a un filare su un lato dei lati lunghi.
            tu = ~self.belt_u[k][ju] & (du < TRACK_HALF)
            off = self.width_v[k][jv] / 2 + 4.0
            tv = self.belt_v[k][jv] & (np.abs(dv - off) < TRACK_HALF) & (lo_v < hi_v)
            belt[m] = bv | bu
            track[m] |= tu | tv
        belt &= ~track                               # varchi nei filari dove passa una carrareccia
        return crop, belt, track, ang


def layout_grid(xs, ys, strip=1024):
    """Disposizione su una griglia di colonne xs e righe ys (m), a strisce di righe per contenere la memoria."""
    d = Districts()
    crop = np.zeros((ys.size, xs.size), np.int8)
    ang = np.zeros((ys.size, xs.size), np.uint8)
    belt = np.zeros((ys.size, xs.size), bool)
    track = np.zeros((ys.size, xs.size), bool)
    for r0 in range(0, ys.size, strip):
        x, y = np.meshgrid(xs, ys[r0:r0 + strip])
        crop[r0:r0 + strip], belt[r0:r0 + strip], track[r0:r0 + strip], ang[r0:r0 + strip] = d.layout(x, y)
    return crop, belt, track, ang


def colors():
    return np.array([c[2] for c in CROPS], np.float32)


def main():
    from compose import write_png
    data = '/media/randolph/Data/Melchior-dati/terreno/composto'
    lc = np.load(f'{data}/copertura_10m.npy')
    n = lc.shape[0]
    ys = SIZE - (np.arange(n) + 0.5) * 10.0
    xs = (np.arange(n) + 0.5) * 10.0
    crop, belt, track, _ = layout_grid(xs, ys)
    fields = lc == 40
    rgb = np.where(fields[..., None], colors()[crop] ** (1 / 2.2) * 255, 200)
    rgb[(lc == 10)] = (40, 80, 35)
    rgb[(lc == 80)] = (60, 100, 180)
    rgb[belt & fields] = (30, 70, 25)
    rgb[track & fields] = (150, 120, 90)
    write_png(f'{data}/campi.png', np.clip(rgb[::2, ::2], 0, 255))
    print(f'filari {100 * (belt & fields).mean():.1f}% della mappa, carrarecce {100 * (track & fields).mean():.1f}%')
    for i, c in enumerate(CROPS):
        print(f'{c[0]}: {100 * ((crop == i) & fields).sum() / fields.sum():.0f}% dei coltivi')


if __name__ == '__main__':
    main()
