"""Edifici procedurali di Zarevlia: case rurali, stalle, condomini prefabbricati, capannoni, hangar, chiesa con campanile,
silos e ciminiere, ciascuno negli stati intatto, danneggiato e crollato (solo aspetto).

Ogni modello ha dimensioni nominali (asse lungo x, base a z = 0, centrato in x e y); in gioco si scala alle dimensioni
dell'edificio di villages.py. Si scrivono <dati>/modelli/edifici/<Tipo>_<forma>_<stato>.glb, dimensioni.json (misure
nominali) e collisioni.json (forme semplici per il simulatore).

I colori dei muri delle case e dei tetti si scelgono per istanza nel materiale (Muro_casa, Tetto_casa): i modelli
differiscono solo per forma e stato.

Uso: python3 -I buildings.py"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mesh import Mesh, rot_x, rot_z

OUT = '/media/randolph/Data/Melchior-dati/modelli/edifici'


# ---- Elementi comuni.
def window(m, x, y, z, w, h, side, frame='Infisso'):
    """Finestra su una facciata con normale ±y (side = ±1): cornice e vetro appena sporgenti."""
    m.box(frame, (w + 0.16, 0.10, h + 0.16), center=(x, y + side * 0.03, z))
    m.box('Vetro', (w, 0.10, h), center=(x, y + side * 0.06, z))


def window_x(m, x, y, z, w, h, side, frame='Infisso'):
    """Finestra su una facciata con normale ±x."""
    m.box(frame, (0.10, w + 0.16, h + 0.16), center=(x + side * 0.03, y, z))
    m.box('Vetro', (0.10, w, h), center=(x + side * 0.06, y, z))


def gable_roof(m, L, W, z_eave, pitch_deg, over=0.5, mat='Tetto_casa', attic='Muro_casa', thick=0.15):
    """Tetto a due falde lungo x: sottotetto (frontoni) e due falde con gronda sporgente. Restituisce la quota del colmo."""
    t = np.tan(np.radians(pitch_deg))
    ridge = z_eave + (W / 2) * t
    m.prism(attic, [(-W / 2, z_eave), (W / 2, z_eave), (0, ridge)], L)
    ye, ze = W / 2 + over, z_eave - over * t
    for sgn in (1, -1):
        dy, dz = sgn * ye, ze - ridge - 0.12
        length = float(np.hypot(dy, dz))
        th = np.arctan2(dz, dy)
        m.box(mat, (L + 2 * over * 0.6, length, thick), center=(0, dy / 2, ridge + 0.12 + dz / 2), R=rot_x(th))
    return ridge


def hip_roof(m, L, W, z_eave, pitch_deg, over=0.5, mat='Tetto_casa'):
    """Tetto a padiglione (quattro falde)."""
    t = np.tan(np.radians(pitch_deg))
    hx, hy = L / 2 + over, W / 2 + over
    ze = z_eave - over * t
    ridge = ze + hy * t
    rx = max(0.3, hx - hy)
    v = [(-hx, -hy, ze), (hx, -hy, ze), (hx, hy, ze), (-hx, hy, ze), (-rx, 0, ridge), (rx, 0, ridge)]
    f = [(0, 3, 2, 1), (0, 1, 5, 4), (2, 3, 4, 5), (1, 2, 5), (3, 0, 4)]
    m.add(mat, v, f)
    return ridge


def rubble(m, rng, L, W, h, n=10, mat='Macerie'):
    for _ in range(n):
        c = (rng.uniform(-L / 2, L / 2) * 0.9, rng.uniform(-W / 2, W / 2) * 0.9, 0)
        r = rng.uniform(0.6, 1.6) * max(1.0, min(L, W) / 8)
        m.blob(mat, (r * 1.3, r, r * h * rng.uniform(0.3, 0.6)), center=c, rings=4, segs=7, rng=rng, bumps=0.35)


def broken_walls(m, rng, L, W, H, mat, thick=0.45, seg=2.5):
    """Muri perimetrali spezzati ad altezze diverse (edificio crollato)."""
    for sx, sy, length, along_x in ((0, -W / 2, L, True), (0, W / 2, L, True), (-L / 2, 0, W, False), (L / 2, 0, W, False)):
        n = max(1, int(length / seg))
        for k in range(n):
            if rng.random() < 0.25:
                continue
            h = H * rng.uniform(0.15, 0.75)
            p = -length / 2 + (k + 0.5) * length / n
            size = (length / n + 0.02, thick, h + 1) if along_x else (thick, length / n + 0.02, h + 1)
            c = (p, sy, h / 2 - 0.5) if along_x else (sx, p, h / 2 - 0.5)
            m.box(mat, size, center=c)


def plinth(m, L, W, h=0.5):
    m.box('Cemento', (L + 0.2, W + 0.2, h + 1.0), center=(0, 0, h / 2 - 0.5))


def box_shape(c, half, mat='rigido'):
    return {'forma': 'scatola', 'materiale': mat, 'centro': list(map(float, c)), 'mezze': list(map(float, half))}


def cyl_shape(c, r, hz):
    return {'forma': 'cilindro', 'materiale': 'rigido', 'centro': list(map(float, c)), 'mezze': [float(r), float(r), float(hz)]}


# ---- Case rurali: 10 × 8 m, muri di 3,4 m.
def casa(rng, forma, stato):
    L, W, H = 10.0, 8.0, 3.4
    m = Mesh()
    plinth(m, L, W)
    if stato == 'crollato':
        broken_walls(m, rng, L, W, H, 'Muro_casa')
        rubble(m, rng, L, W, 2.0, n=9)
        for _ in range(3):
            m.box('Legno', (0.16, W * 0.9, 0.16), center=(rng.uniform(-3, 3), 0, rng.uniform(0.4, 1.2)), R=rot_z(rng.uniform(-0.6, 0.6)) @ rot_x(rng.uniform(-0.4, 0.4)))
        return m, [box_shape((0, 0, 0.9), (L / 2, W / 2, 0.9))]
    m.box('Muro_casa', (L, W, H), center=(0, 0, H / 2))
    for x in (-L / 3, 0, L / 3):
        for side in (1, -1):
            if side == -1 and x == 0:
                m.box('Infisso', (1.2, 0.12, 2.3), center=(0, -W / 2 - 0.03, 1.15))
                m.box('Legno', (1.0, 0.12, 2.1), center=(0, -W / 2 - 0.06, 1.05))
            else:
                window(m, x, side * W / 2, 1.75, 1.1, 1.3, side)
    for side in (1, -1):
        window_x(m, side * L / 2, 0, 1.75, 1.0, 1.2, side)
    shapes = [box_shape((0, 0, H / 2), (L / 2, W / 2, H / 2))]
    if forma == 2:                                   # annesso (veranda o ripostiglio) su un lato corto
        m.box('Muro_casa', (3.0, W * 0.6, 2.6), center=(L / 2 + 1.5, 0, 1.3))
        m.box('Tetto_casa', (3.4, W * 0.6 + 0.4, 0.15), center=(L / 2 + 1.6, 0, 2.7), R=rot_x(0) @ np.array([[np.cos(-0.15), 0, np.sin(-0.15)], [0, 1, 0], [-np.sin(-0.15), 0, np.cos(-0.15)]]))
        window(m, L / 2 + 1.5, -W * 0.3, 1.6, 0.9, 1.0, -1)
        shapes.append(box_shape((L / 2 + 1.5, 0, 1.3), (1.5, W * 0.3, 1.3)))
    if stato == 'danneggiato':
        # Senza tetto: restano i frontoni (falde a due) e qualche trave bruciata.
        if forma != 1:
            t = np.tan(np.radians(38))
            for sx in (-1, 1):
                m.prism('Muro_casa', [(-W / 2, H), (W / 2, H), (0, H + W / 2 * t)], 0.4, center=(sx * (L / 2 - 0.2), 0, 0))
        for k in range(4):
            if rng.random() < 0.6:
                m.box('Legno', (0.16, W + 0.4, 0.16), center=(-L / 2 + 1.5 + k * 2.4, 0, H + 0.1), R=rot_x(rng.uniform(-0.25, 0.25)))
        rubble(m, rng, L * 0.8, W * 0.8, 1.2, n=4)
        return m, shapes
    ridge = hip_roof(m, L, W, H, 30) if forma == 1 else gable_roof(m, L, W, H, 38)
    m.box('Mattone', (0.5, 0.5, 1.6), center=(L / 4, W / 6, ridge - 0.4))
    shapes.append(box_shape((0, 0, (H + ridge) / 2), (L / 2, W / 4, (ridge - H) / 2)))
    return m, shapes


# ---- Stalla dell'azienda collettiva: 60 × 12 m, muri di 3,5 m.
def stalla(rng, stato):
    L, W, H = 60.0, 12.0, 3.5
    m = Mesh()
    plinth(m, L, W, 0.4)
    if stato == 'crollato':
        broken_walls(m, rng, L, W, H, 'Mattone', seg=4.0)
        rubble(m, rng, L, W, 2.0, n=18)
        return m, [box_shape((0, 0, 1.0), (L / 2, W / 2, 1.0))]
    m.box('Mattone', (L, W, H), center=(0, 0, H / 2))
    for k in range(11):
        x = -L / 2 + 5 + k * 5
        for side in (1, -1):
            window(m, x, side * W / 2, 2.6, 1.6, 0.7, side)
    for side in (1, -1):
        m.box('Lamiera_ruggine', (0.15, 3.6, 3.0), center=(side * (L / 2 + 0.05), 0, 1.5))
    t = np.tan(np.radians(22))
    ridge = H + W / 2 * t
    m.prism('Mattone', [(-W / 2, H), (W / 2, H), (0, ridge)], L)
    nseg = 10
    for sgn in (1, -1):
        dy, dz = sgn * (W / 2 + 0.4), -(W / 2 + 0.4) * t
        for k in range(nseg):
            if stato == 'danneggiato' and rng.random() < 0.35:
                continue
            x = -L / 2 + (k + 0.5) * L / nseg
            m.box('Tetto_casa', (L / nseg + 0.02, float(np.hypot(dy, dz)), 0.12), center=(x, dy / 2, ridge + 0.1 + dz / 2), R=rot_x(np.arctan2(dz, dy)))
    return m, [box_shape((0, 0, H / 2), (L / 2, W / 2, H / 2)), box_shape((0, 0, (H + ridge) / 2), (L / 2, W / 4, (ridge - H) / 2))]


# ---- Condominio prefabbricato: 60 × 12 m, 5 o 9 piani di 3 m, in quattro sezioni di scala.
def condominio(rng, piani, stato):
    L, W, fh = 60.0, 12.0, 3.0
    H = piani * fh + 1.0
    m = Mesh()
    plinth(m, L, W, 0.8)
    nsec = 4
    sec = L / nsec
    shapes = []
    for s in range(nsec):
        x0 = -L / 2 + s * sec
        floors = piani
        if stato == 'danneggiato' and s == 3:
            floors = piani - 2                                   # ultimi piani di una sezione crollati
        if stato == 'crollato':
            floors = piani if s < 2 else int(piani * rng.uniform(0.2, 0.45))
        hs = floors * fh + 1.0
        m.box('Pannelli', (sec + 0.01, W, hs), center=(x0 + sec / 2, 0, hs / 2))
        m.box('Cemento', (sec + 0.01, W + 0.4, 0.6), center=(x0 + sec / 2, 0, hs + 0.3))      # cornicione
        shapes.append(box_shape((x0 + sec / 2, 0, hs / 2), (sec / 2, W / 2, hs / 2)))
        for f in range(floors):
            z = 1.0 + f * fh + 1.5
            for k in range(5):
                x = x0 + (k + 0.5) * sec / 5
                window(m, x, W / 2, z, 1.4, 1.4, 1)
                window(m, x, -W / 2, z, 1.4, 1.4, -1)
                if k % 2 == 1 and f > 0:                          # balconi sulla facciata posteriore
                    m.box('Cemento', (2.6, 1.1, 0.15), center=(x, W / 2 + 0.55, z - 0.9))
                    m.box('Cemento', (2.6, 0.1, 1.0), center=(x, W / 2 + 1.1, z - 0.35))
        # Ingresso con pensilina sulla facciata principale.
        m.box('Legno', (1.6, 0.12, 2.2), center=(x0 + sec / 2, -W / 2 - 0.06, 1.9))
        m.box('Cemento', (3.0, 1.6, 0.2), center=(x0 + sec / 2, -W / 2 - 0.8, 3.3))
        if floors == piani:
            m.box('Cemento', (3.0, 3.0, 2.4), center=(x0 + sec / 2, 0, hs + 1.2 + 0.6))      # locale macchine
    if stato == 'crollato':
        rubble(m, rng, L * 0.5, W * 1.6, H * 0.35, n=14)
    if stato == 'danneggiato':
        rubble(m, rng, sec, W, 2.0, n=4)
    return m, shapes


# ---- Capannone: 70 × 28 m, 12 m.
def capannone(rng, stato):
    L, W, H = 70.0, 28.0, 12.0
    m = Mesh()
    plinth(m, L, W, 0.4)
    if stato == 'crollato':
        broken_walls(m, rng, L, W, H, 'Lamiera_ruggine', thick=0.3, seg=6.0)
        for k in range(6):
            m.box('Lamiera', (12, 10, 0.2), center=(rng.uniform(-25, 25), rng.uniform(-8, 8), rng.uniform(0.5, 3)),
                  R=rot_z(rng.uniform(0, 3)) @ rot_x(rng.uniform(-0.5, 0.5)))
        rubble(m, rng, L, W, 2.0, n=10)
        return m, [box_shape((0, 0, 2.0), (L / 2, W / 2, 2.0))]
    m.box('Lamiera', (L, W, H), center=(0, 0, H / 2))
    for side in (1, -1):
        m.box('Vetro', (L - 6, 0.12, 1.5), center=(0, side * (W / 2 + 0.04), H - 2.5))
        m.box('Lamiera_ruggine', (0.15, 8.0, 7.0), center=(side * (L / 2 + 0.05), 0, 3.5))
    # Tetto: lastre con lucernari; danneggiato, alcune lastre mancano.
    for k in range(7):
        if stato == 'danneggiato' and rng.random() < 0.4:
            continue
        m.box('Tetto_casa', (L / 7 + 0.02, W + 0.6, 0.3), center=(-L / 2 + (k + 0.5) * L / 7, 0, H + 0.15))
    m.box('Cemento', (L + 0.4, 0.4, 1.0), center=(0, W / 2, H + 0.5))
    m.box('Cemento', (L + 0.4, 0.4, 1.0), center=(0, -W / 2, H + 0.5))
    return m, [box_shape((0, 0, H / 2), (L / 2, W / 2, H / 2))]


# ---- Hangar ad arco: 40 × 24 m, 9 m.
def hangar(rng, stato):
    L, W, H = 40.0, 24.0, 9.0
    m = Mesh()
    plinth(m, L, W, 0.3)
    h = H if stato != 'crollato' else H * 0.45
    prof = [(W / 2 * np.cos(a), h * np.sin(a)) for a in np.linspace(0, np.pi, 13)]
    m.prism('Lamiera', prof, L)
    for side in (1, -1):
        m.box('Lamiera_ruggine', (0.2, W * 0.7, h * 0.75), center=(side * (L / 2 + 0.1), 0, h * 0.375))
    if stato == 'crollato':
        rubble(m, rng, L, W, 1.5, n=8)
    return m, [box_shape((0, 0, h / 2), (L / 2, W / 2 * 0.85, h / 2))]


# ---- Chiesa (navata 20 × 12 m) e campanile (6 × 6 × 24 m).
def onion(m, c, r, h, mat='Oro'):
    m.cylinder('Tetto_chiesa', r * 0.75, r * 0.75, h * 0.35, segs=12, center=c)
    m.blob(mat, (r, r, h * 0.45), center=(c[0], c[1], c[2] + h * 0.35 + h * 0.3), rings=8, segs=12, bumps=0.0)
    m.cone(mat, r * 0.45, h * 0.45, segs=10, center=(c[0], c[1], c[2] + h * 0.35 + h * 0.55))
    top = c[2] + h * 1.0
    m.box('Oro', (0.12, 0.12, 2.0), center=(c[0], c[1], top + 1.0))
    m.box('Oro', (0.12, 0.9, 0.12), center=(c[0], c[1], top + 1.4))


def chiesa(rng, stato):
    L, W, H = 20.0, 12.0, 9.0
    m = Mesh()
    plinth(m, L, W, 0.6)
    if stato == 'crollato':
        broken_walls(m, rng, L, W, H, 'Intonaco_chiesa', thick=0.8, seg=3.0)
        rubble(m, rng, L, W, 3.0, n=12)
        return m, [box_shape((0, 0, 2.0), (L / 2, W / 2, 2.0))]
    m.box('Intonaco_chiesa', (L, W, H), center=(0, 0, H / 2))
    apse = [(W / 2 * 0.7 * np.cos(a), W / 2 * 0.7 * np.sin(a)) for a in np.linspace(-np.pi / 2, np.pi / 2, 7)]
    m.add('Intonaco_chiesa', [(L / 2 + x, y, z) for x, y in apse for z in (0, H * 0.8)],
          [tuple(range(0, 14, 2))[::-1], tuple(range(1, 14, 2))] + [(2 * k, 2 * k + 2, 2 * k + 3, 2 * k + 1) for k in range(6)])
    for k in range(4):
        for side in (1, -1):
            window(m, -L / 2 + 2.5 + k * 5, side * W / 2, H * 0.6, 1.2, 2.8, side)
    m.box('Legno', (0.12, 2.2, 3.4), center=(-L / 2 - 0.06, 0, 1.7))
    gable_roof(m, L, W, H, 35, over=0.4, mat='Tetto_chiesa', attic='Intonaco_chiesa')
    if stato == 'danneggiato':
        rubble(m, rng, L * 0.6, W * 0.6, 1.0, n=4)
    else:
        onion(m, (0, 0, H + W / 2 * np.tan(np.radians(35)) - 0.5), 2.0, 5.0)
    return m, [box_shape((0, 0, H / 2), (L / 2, W / 2, H / 2))]


def campanile(rng, stato):
    S, H = 6.0, 18.0
    m = Mesh()
    plinth(m, S, S, 0.6)
    if stato == 'crollato':
        h = H * 0.4
        m.box('Intonaco_chiesa', (S, S, h), center=(0, 0, h / 2))
        rubble(m, rng, S * 2, S * 2, 2.5, n=6)
        return m, [box_shape((0, 0, h / 2), (S / 2, S / 2, h / 2))]
    m.box('Intonaco_chiesa', (S, S, H), center=(0, 0, H / 2))
    for side in (1, -1):                                       # aperture della cella campanaria
        m.box('Vetro', (2.0, 0.12, 3.0), center=(0, side * (S / 2 + 0.03), H - 2.5))
        m.box('Vetro', (0.12, 2.0, 3.0), center=(side * (S / 2 + 0.03), 0, H - 2.5))
    m.box('Tetto_chiesa', (S + 0.4, S + 0.4, 0.4), center=(0, 0, H + 0.2))
    onion(m, (0, 0, H + 0.4), 2.2, 6.0)
    return m, [box_shape((0, 0, H / 2), (S / 2, S / 2, H / 2)), cyl_shape((0, 0, H + 3.5), 2.2, 3.5)]


# ---- Silos (6 × 16 m) e ciminiera (4 × 55 m).
def silos(rng, stato):
    m = Mesh()
    h = 13.0 if stato != 'crollato' else 6.0
    m.cylinder('Cemento', 3.0, 3.0, h + 1.0, segs=16, center=(0, 0, -1.0))
    if stato != 'crollato':
        m.cone('Lamiera', 3.1, 3.0, segs=16, center=(0, 0, h))
        for z in (3, 6, 9, 12):
            m.cylinder('Lamiera_ruggine', 3.05, 3.05, 0.25, segs=16, center=(0, 0, z))
    else:
        rubble(m, rng, 8, 8, 2.0, n=5)
    return m, [cyl_shape((0, 0, (h + 3) / 2), 3.0, (h + 3) / 2)]


def ciminiera(rng, stato):
    m = Mesh()
    h = 55.0 if stato != 'crollato' else 22.0
    r1 = 2.0 - 0.8 * h / 55.0
    m.cylinder('Mattone', 2.0, r1, h + 1.0, segs=14, center=(0, 0, -1.0))
    for z in np.arange(8, h - 2, 9):
        r = 2.0 - 0.8 * z / 55.0
        m.cylinder('Cemento', r + 0.08, r + 0.08, 0.5, segs=14, center=(0, 0, z))
    if stato == 'crollato':
        rubble(m, rng, 10, 10, 3.0, n=6)
    return m, [cyl_shape((0, 0, h / 2), 1.8, h / 2)]


MODELS = {
    # tipo: (dimensioni nominali l, w, h usate per la scala, {nome del modello: funzione})
    'casa': ((10.0, 8.0, 3.4), {f'Casa_{f}_{s}': (lambda r, f=f, s=s: casa(r, f, s)) for f in range(3) for s in ('intatto', 'danneggiato', 'crollato')}),
    'stalla': ((60.0, 12.0, 5.5), {f'Stalla_{s}': (lambda r, s=s: stalla(r, s)) for s in ('intatto', 'danneggiato', 'crollato')}),
    'condominio': ((60.0, 12.0, 16.0), {f'Condominio_{p}_{s}': (lambda r, p=p, s=s: condominio(r, p, s)) for p in (5, 9)
                                         for s in ('intatto', 'danneggiato', 'crollato')}),
    'capannone': ((70.0, 28.0, 12.0), {f'Capannone_{s}': (lambda r, s=s: capannone(r, s)) for s in ('intatto', 'danneggiato', 'crollato')}),
    'hangar': ((40.0, 24.0, 9.0), {f'Hangar_{s}': (lambda r, s=s: hangar(r, s)) for s in ('intatto', 'crollato')}),
    'chiesa': ((22.0, 12.0, 9.0), {f'Chiesa_{s}': (lambda r, s=s: chiesa(r, s)) for s in ('intatto', 'danneggiato', 'crollato')}),
    'campanile': ((6.0, 6.0, 24.0), {f'Campanile_{s}': (lambda r, s=s: campanile(r, s)) for s in ('intatto', 'crollato')}),
    'silos': ((6.0, 6.0, 16.0), {f'Silos_{s}': (lambda r, s=s: silos(r, s)) for s in ('intatto', 'crollato')}),
    'ciminiera': ((4.0, 4.0, 55.0), {f'Ciminiera_{s}': (lambda r, s=s: ciminiera(r, s)) for s in ('intatto', 'crollato')}),
}


def main():
    os.makedirs(OUT, exist_ok=True)
    rng = np.random.default_rng(2718)
    dims, coll = {}, {}
    for kind, (nominal, models) in MODELS.items():
        for name, fn in models.items():
            m, shapes = fn(rng)
            m.write_glb(f'{OUT}/{name}.glb', name)
            dims[name] = {'tipo': kind, 'l': nominal[0], 'w': nominal[1], 'h': nominal[2]}
            coll[f'SM_{name}'] = {'forme': shapes}
            print(f'{name}: {m.triangles()} triangoli')
    json.dump(dims, open(f'{OUT}/dimensioni.json', 'w'), indent=1)
    json.dump(coll, open(f'{OUT}/collisioni.json', 'w'), indent=1)


if __name__ == '__main__':
    main()
