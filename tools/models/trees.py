"""Alberi procedurali della foresta-steppa di Zarevlia, alti 1 m (in gioco si scalano all'altezza dell'albero). Le specie
sono quelle della foresta-steppa dell'Europa orientale (47–50° N, clima continentale), ciascuna nel suo habitat (export_tile.py):

- Quercia (farnia): tronco corto che si apre in branche, chioma larga di più nuvole; querceti di altopiano e forre.
- Frassino (maggiore): tronco dritto, chioma ovata più rada; con la quercia nei querceti e nei filari.
- Pino (silvestre): tronco dritto e nudo per due terzi, palchi irregolari in cima; terrazzi sabbiosi dei fiumi.
- Betulla: tronco bianco sottile, chioma ovale leggera; con il pino sulle sabbie.
- Salice (bianco): tronco corto inclinato che si divide, chioma larga e irregolare, verde argenteo; rive e golene.
- Pioppo (nero): alto, chioma ovale ampia; rive e golene.
- Robinia: tronco sottile un po' inclinato, chioma alta e stretta; filari frangivento.

Per ogni specie si scrivono alcune varianti (<Specie>_<n>.glb) e un file collisioni.json con le forme semplici per il
simulatore (cilindro del tronco, cono o scatola della chioma, in frazioni dell'altezza).

Uso: python3 -I trees.py   → <dati>/modelli/alberi/"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mesh import Mesh, rot_x, rot_y, rot_z

OUT = '/media/randolph/Data/Melchior-dati/modelli/alberi'
VARIANTS = 3


def shapes(r_trunk, h_trunk, r_crown, z_crown):
    """Forme di collisione in metri del modello (alto 1 m): tronco rigido e chioma di fogliame a cono."""
    return {'forme': [{'forma': 'cilindro', 'materiale': 'rigido', 'centro': [0, 0, h_trunk / 2], 'mezze': [r_trunk, r_trunk, h_trunk / 2]},
                      {'forma': 'cono', 'materiale': 'fogliame', 'centro': [0, 0, (z_crown + 1) / 2],
                       'mezze': [r_crown, r_crown, (1 - z_crown) / 2]}]}


def tilt(rng, deg):
    return rot_z(rng.uniform(0, 2 * np.pi)) @ rot_x(np.radians(rng.uniform(-deg, deg)))


def pino(rng):
    m = Mesh()
    h_trunk = rng.uniform(0.62, 0.72)
    m.cylinder('Corteccia', 0.022, 0.010, 0.92, segs=7, rng=rng, jitter=0.15)
    # Palchi: 5–7 strati di rami, ciascuno un disco irregolare di "ciuffi", dal basso della chioma alla cima.
    layers = rng.integers(5, 8)
    for i in range(layers):
        f = i / (layers - 1)
        z = h_trunk + f * (0.98 - h_trunk)
        r = (0.20 + 0.06 * rng.normal()) * (1 - 0.65 * f)
        for k in range(rng.integers(3, 6)):
            a = rng.uniform(0, 2 * np.pi)
            d = r * rng.uniform(0.2, 0.7)
            c = (np.cos(a) * d, np.sin(a) * d, z + rng.uniform(-0.02, 0.02))
            m.blob('Aghi', (r * rng.uniform(0.45, 0.7), r * rng.uniform(0.45, 0.7), 0.045 + 0.02 * rng.random()), center=c,
                   rings=4, segs=7, rng=rng, bumps=0.3)
    return m, shapes(0.02, 0.92, 0.22, h_trunk - 0.04)


def quercia(rng):
    m = Mesh()
    split = rng.uniform(0.28, 0.38)
    m.cylinder('Corteccia', 0.045, 0.034, split + 0.02, segs=8, rng=rng, jitter=0.12)
    # Branche: 3–4 rami inclinati che partono dalla biforcazione.
    tips = []
    n = rng.integers(3, 5)
    for k in range(n):
        a = 2 * np.pi * k / n + rng.uniform(-0.4, 0.4)
        inc = np.radians(rng.uniform(25, 45))
        L = rng.uniform(0.25, 0.35)
        R = rot_z(a) @ rot_y(inc)
        m.cylinder('Corteccia', 0.026, 0.012, L, segs=6, center=(0, 0, split), R=R)
        tips.append(np.array([0, 0, split]) + R @ np.array([0, 0, L]))
    # Chioma: una nuvola per branca più una centrale, larghe e un po' schiacciate.
    for t in tips + [np.array([0, 0, 0.72])]:
        r = rng.uniform(0.16, 0.22)
        m.blob('Foglie', (r * 1.15, r * 1.15, r * 0.85), center=t + np.array([0, 0, 0.06]), rings=6, segs=9, rng=rng, bumps=0.25)
    return m, shapes(0.04, split + 0.05, 0.42, split)


def robinia(rng):
    m = Mesh()
    lean = tilt(rng, 4)
    m.cylinder('Corteccia', 0.018, 0.009, 0.75, segs=6, R=lean)
    top = lean @ np.array([0, 0, 0.75])
    # Chioma alta e stretta: una pila di nuvole lungo il tronco superiore.
    for k in range(5):
        z = 0.42 + 0.12 * k
        p = lean @ np.array([0, 0, z]) + np.array([rng.normal(0, 0.02), rng.normal(0, 0.02), 0])
        r = 0.13 * (1 - 0.12 * abs(k - 2)) * rng.uniform(0.85, 1.15)
        m.blob('Foglie_chiare', (r, r, r * 1.1), center=p, rings=5, segs=8, rng=rng, bumps=0.3)
    return m, shapes(0.018, 0.75, 0.17, 0.32)


def frassino(rng):
    m = Mesh()
    lean = tilt(rng, 3)
    m.cylinder('Corteccia', 0.028, 0.012, 0.8, segs=7, R=lean, rng=rng, jitter=0.1)
    for k in range(rng.integers(3, 5)):                       # rami principali obliqui
        a = rng.uniform(0, 2 * np.pi)
        z = rng.uniform(0.38, 0.55)
        R = rot_z(a) @ rot_y(np.radians(rng.uniform(30, 50)))
        m.cylinder('Corteccia', 0.014, 0.006, rng.uniform(0.18, 0.26), segs=5, center=lean @ np.array([0, 0, z]), R=R)
    for k in range(rng.integers(6, 9)):                       # chioma ovata di nuvole piccole e rade
        z = rng.uniform(0.45, 0.88)
        r = 0.11 + 0.06 * rng.random()
        spread = 0.22 * np.sin(np.pi * (z - 0.4) / 0.6)
        a = rng.uniform(0, 2 * np.pi)
        c = lean @ np.array([np.cos(a) * spread * rng.random(), np.sin(a) * spread * rng.random(), z])
        m.blob('Foglie_chiare', (r, r, r * 0.9), center=c, rings=5, segs=8, rng=rng, bumps=0.3)
    return m, shapes(0.028, 0.5, 0.3, 0.4)


def betulla(rng):
    m = Mesh()
    lean = tilt(rng, 6)
    m.cylinder('Corteccia_betulla', 0.016, 0.006, 0.88, segs=6, R=lean)
    for k in range(7):
        z = 0.45 + 0.07 * k
        r = (0.12 - 0.012 * abs(k - 3)) * rng.uniform(0.85, 1.15)
        c = lean @ np.array([rng.normal(0, 0.03), rng.normal(0, 0.03), z])
        m.blob('Foglie_chiare', (r, r, r * 1.15), center=c, rings=5, segs=8, rng=rng, bumps=0.35)
    return m, shapes(0.016, 0.5, 0.17, 0.38)


def salice(rng):
    m = Mesh()
    lean = tilt(rng, 14)
    split = rng.uniform(0.18, 0.28)
    m.cylinder('Corteccia', 0.05, 0.04, split + 0.02, segs=8, R=lean, rng=rng, jitter=0.15)
    base = lean @ np.array([0, 0, split])
    tips = []
    for k in range(rng.integers(3, 5)):                       # più fusti divaricati
        a = rng.uniform(0, 2 * np.pi)
        R = rot_z(a) @ rot_y(np.radians(rng.uniform(25, 55)))
        L = rng.uniform(0.3, 0.45)
        m.cylinder('Corteccia', 0.024, 0.01, L, segs=6, center=base, R=R)
        tips.append(base + R @ np.array([0, 0, L]))
    for t in tips:                                            # chioma larga, irregolare e un po' ricadente
        r = rng.uniform(0.18, 0.26)
        m.blob('Foglie_salice', (r * 1.2, r * 1.2, r * 0.8), center=t - np.array([0, 0, 0.04]), rings=6, segs=9, rng=rng, bumps=0.35)
    return m, shapes(0.05, split + 0.05, 0.5, split)


def pioppo(rng):
    m = Mesh()
    m.cylinder('Corteccia', 0.03, 0.012, 0.9, segs=7, rng=rng, jitter=0.1)
    for k in range(9):                                        # chioma ovale alta e ampia
        z = 0.38 + 0.07 * k
        r = (0.17 - 0.016 * abs(k - 4)) * rng.uniform(0.85, 1.15)
        a = rng.uniform(0, 2 * np.pi)
        d = rng.uniform(0, 0.06)
        m.blob('Foglie', (r, r, r * 1.1), center=(np.cos(a) * d, np.sin(a) * d, z), rings=5, segs=8, rng=rng, bumps=0.3)
    return m, shapes(0.03, 0.45, 0.22, 0.3)


def lods(m, rng):
    """Livelli di dettaglio 1 e 2 di un albero già normalizzato: tronco fino alla chioma e chioma come una pila di tre
    nuvole (LOD1) o una sola (LOD2), che ricalcano l'ingombro della chioma del modello pieno."""
    crown = [np.concatenate(P) for mat, (P, N, I) in m.sections.items() if not mat.startswith('Corteccia') and P]
    bark = next(mat for mat in m.sections if mat.startswith('Corteccia'))
    leaf = next(mat for mat in m.sections if not mat.startswith('Corteccia'))
    C = np.concatenate(crown)
    lo, hi = C.min(axis=0), C.max(axis=0)
    c, r = (lo + hi) / 2, (hi - lo) / 2
    out = []
    for n, segs, rings in ((3, 7, 4), (1, 6, 3)):
        l = Mesh()
        l.cylinder(bark, 0.02, 0.012, lo[2] + r[2] * 0.4, segs=segs - 2, caps=False)
        for k in range(n):
            z = lo[2] + r[2] * (1 + (k - (n - 1) / 2) * (2 / n) * 0.9) if n > 1 else c[2]
            s = 1.0 if n == 1 else 0.75 + 0.25 * (1 - abs(k - 1))
            l.blob(leaf, (r[0] * s, r[1] * s, r[2] / (n * 0.75)), center=(c[0], c[1], z), rings=rings, segs=segs, rng=rng, bumps=0.15)
        out.append(l)
    return out


def normalize(m):
    """Base del tronco nell'origine e altezza 1 m: la scala in gioco è l'altezza dell'albero."""
    lo, hi = m.bounds()
    s = 1.0 / (hi[2] - lo[2])
    for mat, (P, N, I) in m.sections.items():
        for i in range(len(P)):
            P[i] = (P[i] - np.array([0, 0, lo[2]])) * s
    return m


# Ordine fisso: l'indice del modello (specie × 3 + variante) è quello scritto da export_tile.py.
SPECIES = (('Pino', pino), ('Quercia', quercia), ('Robinia', robinia), ('Salice', salice), ('Pioppo', pioppo), ('Betulla', betulla),
           ('Frassino', frassino))


def main():
    os.makedirs(OUT, exist_ok=True)
    rng = np.random.default_rng(31415)
    coll = {}
    for name, fn in SPECIES:
        for v in range(VARIANTS):
            m, c = fn(rng)
            normalize(m)
            m.write_glb(f'{OUT}/{name}_{v}.glb', f'{name}_{v}')
            for k, l in enumerate(lods(m, rng), start=1):
                l.write_glb(f'{OUT}/{name}_{v}_LOD{k}.glb', f'{name}_{v}_LOD{k}')
            coll[f'SM_{name}_{v}'] = c
            print(f'{name}_{v}: {m.triangles()} triangoli, ingombro {np.round(m.bounds()[1] - m.bounds()[0], 2).tolist()}')
    json.dump(coll, open(f'{OUT}/collisioni.json', 'w'), indent=1)


if __name__ == '__main__':
    main()
