"""Mezzi, apparati e persone della zona vicina (fase W5, design/10 §2): modelli procedurali e nostri, senza riferimenti a
mezzi reali e senza armi. Autocarro telonato, autocisterna, automobile, furgone, trattore e rimorchio, autobus,
fuoristrada degli osservatori, mezzo con antenna a traliccio; disturbatore a terra, goniometro, postazione di una
squadra droni; figura umana ferma e in due pose del passo.

Convenzioni: metri, muso verso +x, ruote appoggiate a z = 0, mezzi centrati in x e y sull'ingombro (goniometro e persone
restano sul proprio asse: il palo e il corpo). I materiali sono pochi e condivisi (vedi MATERIALI): il colore di
Carrozzeria, Abito_sopra e Abito_sotto si sceglie per istanza. Ogni mezzo ha anche un _LOD1 di sole scatole (≤ 80
triangoli) con gli stessi materiali.

Si scrivono <dati>/modelli/mezzi/<nome>.glb, <nome>_LOD1.glb, dimensioni.json (ingombro reale, triangoli, materiali),
collisioni.json (forme semplici per il simulatore, come per gli edifici) e le anteprime PNG.

Uso: python3 -I vehicles.py [--senza-anteprime]"""
import json, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from mesh import Mesh, rot_x, rot_y

OUT = '/media/randolph/Data/Melchior-dati/modelli/mezzi'

CAR, TELONE, VETRO, GOMMA, SCURO, CHIARO, FARI, SIGLA, MIMETICO = ('Carrozzeria', 'Telone', 'Vetro', 'Gomma', 'Metallo_scuro', 'Metallo_chiaro',
                                                                 'Fari', 'Sigla', 'Mimetico')
PELLE, SOPRA, SOTTO, SCARPE = 'Pelle', 'Abito_sopra', 'Abito_sotto', 'Scarpe'
MATERIALI = {CAR, TELONE, VETRO, GOMMA, SCURO, CHIARO, FARI, SIGLA, MIMETICO, PELLE, SOPRA, SOTTO, SCARPE}
STACCO = 0.03          # sporgenza di vetri e riquadri piatti dalla superficie (m): abbastanza da non sfarfallare da lontano


# ---- Forme di collisione (stesso formato di buildings.py).
def box_shape(c, half):
    return {'forma': 'scatola', 'materiale': 'rigido', 'centro': list(map(float, c)), 'mezze': list(map(float, half))}


def cyl_shape(c, r, hz):
    return {'forma': 'cilindro', 'materiale': 'rigido', 'centro': list(map(float, c)), 'mezze': [float(r), float(r), float(hz)]}


def span_box(x0, x1, hw, z0, z1, yc=0.0):
    """Scatola di collisione fra x0 e x1, larga 2·hw, da z0 a z1."""
    return box_shape(((x0 + x1) / 2, yc, (z0 + z1) / 2), ((x1 - x0) / 2, hw, (z1 - z0) / 2))


# ---- Elementi comuni.
def frame(d):
    """Rotazione che porta l'asse z sulla direzione d."""
    z = np.asarray(d, float)
    z = z / np.linalg.norm(z)
    a = np.array([0.0, 1.0, 0.0]) if abs(z[1]) < 0.9 else np.array([1.0, 0.0, 0.0])
    x = np.cross(a, z)
    x /= np.linalg.norm(x)
    return np.column_stack([x, np.cross(z, x), z])


def strut(m, mat, p0, p1, r0, r1=None, segs=4, caps=False):
    """Asta (tronco di cono) fra due punti: pali, stralli, antenne, arti."""
    p0, p1 = np.asarray(p0, float), np.asarray(p1, float)
    d = p1 - p0
    m.cylinder(mat, r0, r0 if r1 is None else r1, float(np.linalg.norm(d)), segs=segs, center=p0, R=frame(d), caps=caps)


def face(m, mat, pts, hint):
    """Un poligono piano convesso, girato verso hint (così il verso è giusto comunque si elenchino i punti)."""
    P = np.asarray(pts, float)
    if np.cross(P[1] - P[0], P[2] - P[0]) @ np.asarray(hint, float) < 0:
        P = P[::-1]
    m.add(mat, P, [tuple(range(len(P)))])


def extrude_y(m, mat, profile, width, yc=0.0):
    """Prisma: profilo convesso (x, z) estruso lungo y per la larghezza data (fiancate, cabine, parafanghi)."""
    p = list(profile)
    if sum(p[k][0] * p[(k + 1) % len(p)][1] - p[(k + 1) % len(p)][0] * p[k][1] for k in range(len(p))) < 0:
        p = p[::-1]                                      # antiorario guardando verso +y
    n, h = len(p), width / 2
    v = [(x, yc - h, z) for x, z in p] + [(x, yc + h, z) for x, z in p]
    f = [tuple(range(n)), tuple(range(2 * n - 1, n - 1, -1))]
    f += [(k, n + k, n + (k + 1) % n, (k + 1) % n) for k in range(n)]
    m.add(mat, v, f)


def side_poly(m, mat, pts, y, off=STACCO):
    """Poligono (x, z) sulle due fiancate a ±y, appena sporgente: finestrini e riquadri."""
    for s in (1, -1):
        face(m, mat, [(x, s * (y + off), z) for x, z in pts], (0, s, 0))


def panel(m, mat, a, b, width, hint, inset=0.08, off=STACCO):
    """Lastra sul piano inclinato che va da a a b (punti (x, z)), larga width in y: parabrezza e lunotti. hint (x, z)
    dice da che parte è il fuori."""
    a, b = np.asarray(a, float), np.asarray(b, float)
    d = (b - a) / np.linalg.norm(b - a)
    n = np.array([-d[1], d[0]])
    if n @ np.asarray(hint, float) < 0:
        n = -n
    a, b = a + d * inset + n * off, b - d * inset + n * off
    h = width / 2
    face(m, mat, [(a[0], -h, a[1]), (a[0], h, a[1]), (b[0], h, b[1]), (b[0], -h, b[1])], (n[0], 0, n[1]))


def wheel(m, x, y_out, r, w, segs=12, hub=SCURO):
    """Ruota con l'asse lungo y: y_out è la faccia esterna (col segno), la ruota si estende verso l'interno."""
    s = 1.0 if y_out > 0 else -1.0
    m.cylinder(GOMMA, r, r, w, segs=segs, center=(x, min(y_out, y_out - s * w), r), R=rot_x(-np.pi / 2))
    a = np.linspace(0, 2 * np.pi, 8, endpoint=False)
    face(m, hub, [(x + 0.55 * r * np.cos(t), y_out + s * 0.012, r + 0.55 * r * np.sin(t)) for t in a], (0, s, 0))


def axle(m, x, y_out, r, w, segs=12, hub=SCURO):
    wheel(m, x, y_out, r, w, segs, hub)
    wheel(m, x, -y_out, r, w, segs, hub)


def fender(m, mat, x, zc, r, y0, y1, a0=20.0, a1=160.0, n=4, t=0.05):
    """Parafango ad arco sopra una ruota (centro in x, zc), fra y0 e y1, sui due lati."""
    a = np.radians(np.linspace(a0, a1, n + 1))
    for s in (1, -1):
        for k in range(n):
            prof = [(x + rr * np.cos(aa), zc + rr * np.sin(aa)) for rr, aa in ((r, a[k]), (r + t, a[k]), (r + t, a[k + 1]), (r, a[k + 1]))]
            extrude_y(m, mat, prof, abs(y1 - y0), s * (y0 + y1) / 2)


def loft(m, mat, rings, caps=True):
    """Superficie morbida fra anelli successivi (stesso numero di punti, antiorari visti dalla fine): busto e arti."""
    n = len(rings[0])
    V = np.concatenate([np.asarray(r, float) for r in rings])
    f = [(i * n + k, i * n + (k + 1) % n, (i + 1) * n + (k + 1) % n, (i + 1) * n + k) for i in range(len(rings) - 1) for k in range(n)]
    m.add(mat, V, f, smooth=True)
    if caps:
        m.add(mat, V, [tuple(range(n - 1, -1, -1)), tuple(range(len(V) - n, len(V)))])


def obox(m, mat, x0, x1, hw, z0, z1, yc=0.0):
    """Scatola senza fondo (10 triangoli) per i LOD."""
    v = [(x0, yc - hw, z0), (x1, yc - hw, z0), (x1, yc + hw, z0), (x0, yc + hw, z0), (x0, yc - hw, z1), (x1, yc - hw, z1), (x1, yc + hw, z1), (x0, yc + hw, z1)]
    m.add(mat, v, [(4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)])


def xface(m, mat, x, hw, z0, z1, yc=0.0):
    """Rettangolo su una faccia a x costante, girato verso il segno di x (fari, griglie, lunotti)."""
    face(m, mat, [(x, yc - hw, z0), (x, yc + hw, z0), (x, yc + hw, z1), (x, yc - hw, z1)], (1 if x > 0 else -1, 0, 0))


def zface(m, mat, x0, x1, hw, z):
    """Rettangolo orizzontale rivolto in su (tetti, riquadri)."""
    face(m, mat, [(x0, -hw, z), (x1, -hw, z), (x1, hw, z), (x0, hw, z)], (0, 0, 1))


def lod_wheels(l, axles, hub=None):
    """Assi dei LOD: una scatola di gomma per asse, da ruota a ruota; con hub anche un riquadro sul fianco."""
    for x, y_out, r in axles:
        obox(l, GOMMA, x - 0.85 * r, x + 0.85 * r, y_out, 0.0, 2 * r)
        if hub:
            side_poly(l, hub, [(x - 0.4 * r, 0.6 * r), (x + 0.4 * r, 0.6 * r), (x + 0.4 * r, 1.4 * r), (x - 0.4 * r, 1.4 * r)], y_out, off=0.012)


# ---- Cabina degli autocarri (autocarro, autocisterna, mezzo con antenna).
def truck_cab(m, xr, xf, hw, z0, zb, zr, hood):
    """Cabina a muso corto: xr parete di fondo, xf frontale, hw mezza larghezza, z0 fondo, zb linea di cintura, zr tetto,
    hood lunghezza del cofano."""
    xw = xf - hood
    extrude_y(m, CAR, [(xr, z0), (xf, z0), (xf, zb - 0.15), (xf - 0.12, zb), (xr, zb)], 2 * hw)
    hu = hw - 0.05
    extrude_y(m, CAR, [(xr, zb), (xw, zb), (xw - 0.3, zr - 0.05), (xw - 0.45, zr), (xr, zr)], 2 * hu)
    panel(m, VETRO, (xw, zb), (xw - 0.3, zr - 0.05), 2 * hu - 0.2, (1, 0))
    side_poly(m, VETRO, [(xr + 0.25, zb + 0.08), (xw - 0.12, zb + 0.08), (xw - 0.36, zr - 0.15), (xr + 0.25, zr - 0.15)], hu)
    m.box(SCURO, (0.06, 0.9 * hw, zb - z0 - 0.5), center=(xf, 0, (z0 + zb) / 2 + 0.05))            # griglia
    for s in (1, -1):
        m.box(FARI, (0.08, 0.28, 0.18), center=(xf + 0.01, s * 0.74 * hw, z0 + 0.42))
    m.box(SCURO, (0.16, 2 * hw + 0.06, 0.26), center=(xf, 0, z0 + 0.1))                          # paraurti


def lod_cab(l, xr, xf, hw, z0, zb, zr):
    obox(l, CAR, xr, xf, hw, z0, zr)
    xface(l, VETRO, xf + 0.02, hw - 0.12, zb + 0.05, zr - 0.15)
    side_poly(l, VETRO, [(xr + 0.25, zb + 0.05), (xf - 0.15, zb + 0.05), (xf - 0.15, zr - 0.15), (xr + 0.25, zr - 0.15)], hw, off=0.02)
    xface(l, FARI, xf + 0.02, hw - 0.1, z0 + 0.3, z0 + 0.5)


# ---- Autocarro a tre assi (7,5 × 2,5 × 3,2 m), telonato o con cisterna.
def truck_base(m):
    m.box(SCURO, (6.2, 0.9, 0.3), center=(-0.55, 0, 0.85))                                       # telaio
    truck_cab(m, 1.45, 3.65, 1.18, 0.65, 1.75, 2.6, 0.7)
    axle(m, 2.5, 1.25, 0.5, 0.3)
    fender(m, CAR, 2.5, 0.5, 0.56, 1.0, 1.27, 15, 165)
    for x in (-1.6, -2.9):
        axle(m, x, 1.25, 0.5, 0.5)
    for s in (1, -1):
        m.box(SCURO, (2.5, 0.5, 0.05), center=(-2.25, s * 1.0, 1.06))                            # parafango del doppio asse
        m.box(SCURO, (1.1, 0.45, 0.45), center=(0.35, s * 0.95, 0.72))                           # serbatoio e cassetta


def truck_lod():
    l = Mesh()
    lod_cab(l, 1.45, 3.65, 1.18, 0.65, 1.75, 2.6)
    obox(l, SCURO, -3.65, 1.45, 0.5, 0.6, 1.05)
    lod_wheels(l, [(2.5, 1.25, 0.5)])
    obox(l, GOMMA, -3.4, -1.1, 1.25, 0.0, 1.0)
    return l


def autocarro():
    m = Mesh()
    truck_base(m)
    m.box(CAR, (5.1, 2.5, 0.55), center=(-1.2, 0, 1.3))                                          # cassone con le sponde
    m.prism(TELONE, [(-1.22, 1.575), (1.22, 1.575), (1.22, 2.9), (0.7, 3.2), (-0.7, 3.2), (-1.22, 2.9)], 5.0, center=(-1.2, 0, 0))
    l = truck_lod()
    obox(l, CAR, -3.75, 1.35, 1.25, 1.03, 1.575)
    obox(l, TELONE, -3.7, 1.3, 1.22, 1.575, 3.15)
    return m, l, [span_box(-3.75, 1.35, 1.25, 0.0, 3.2), span_box(1.35, 3.73, 1.18, 0.0, 2.6)]


def autocisterna():
    m = Mesh()
    truck_base(m)
    m.box(SCURO, (5.0, 1.6, 0.2), center=(-1.2, 0, 1.1))                                         # culla
    m.cylinder(CAR, 0.98, 0.98, 5.0, segs=14, center=(-3.7, 0, 2.15), R=rot_y(np.pi / 2))
    for x in (-3.1, -1.26, 0.58):                                                                # fasce
        m.cylinder(CHIARO, 1.0, 1.0, 0.12, segs=14, center=(x, 0, 2.15), R=rot_y(np.pi / 2), caps=False)
    for x in (-2.2, -0.2):                                                                       # boccaporti
        m.cylinder(CHIARO, 0.26, 0.26, 0.14, segs=8, center=(x, 0, 3.08))
    m.box(SCURO, (0.3, 1.0, 0.4), center=(-3.6, 0, 0.9))                                         # valvole
    l = truck_lod()
    obox(l, CAR, -3.7, 1.3, 0.9, 1.2, 3.1)
    zface(l, CHIARO, -2.5, 0.1, 0.25, 3.12)
    return m, l, [span_box(-3.7, 1.3, 1.0, 0.0, 3.15), span_box(1.3, 3.73, 1.18, 0.0, 2.6)]


# ---- Berlina compatta (4,2 × 1,7 × 1,45 m).
def auto():
    m = Mesh()
    extrude_y(m, CAR, [(-2.08, 0.3), (2.0, 0.3), (2.1, 0.45), (2.06, 0.68), (0.95, 0.86), (-1.5, 0.86), (-2.1, 0.78), (-2.1, 0.42)], 1.66)
    g = [(-1.55, 0.86), (0.95, 0.86), (0.3, 1.42), (0.1, 1.45), (-0.9, 1.45), (-1.05, 1.42)]
    extrude_y(m, CAR, g, 1.46)
    panel(m, VETRO, g[1], g[2], 1.3, (1, 0))
    panel(m, VETRO, g[0], g[5], 1.3, (-1, 0))
    side_poly(m, VETRO, [(-0.22, 0.92), (0.78, 0.92), (0.28, 1.36), (-0.22, 1.36)], 0.73)
    side_poly(m, VETRO, [(-1.38, 0.92), (-0.32, 0.92), (-0.32, 1.36), (-1.0, 1.36)], 0.73)
    for x in (1.3, -1.25):
        axle(m, x, 0.85, 0.31, 0.2, hub=CHIARO)
        fender(m, CAR, x, 0.31, 0.35, 0.72, 0.87)
    m.box(SCURO, (0.12, 1.6, 0.16), center=(2.07, 0, 0.38))
    m.box(SCURO, (0.12, 1.6, 0.16), center=(-2.07, 0, 0.42))
    m.box(SCURO, (0.06, 0.5, 0.12), center=(2.07, 0, 0.6))
    for s in (1, -1):
        m.box(FARI, (0.08, 0.3, 0.12), center=(2.05, s * 0.58, 0.62))
    l = Mesh()
    obox(l, CAR, -2.1, 2.1, 0.83, 0.3, 0.86)
    obox(l, VETRO, -1.4, 0.7, 0.73, 0.86, 1.42)
    zface(l, CAR, -1.4, 0.7, 0.73, 1.45)
    lod_wheels(l, [(1.3, 0.85, 0.31), (-1.25, 0.85, 0.31)], hub=CHIARO)
    xface(l, FARI, 2.12, 0.75, 0.55, 0.68)
    xface(l, SCURO, 2.12, 0.8, 0.32, 0.46)
    xface(l, SCURO, -2.12, 0.8, 0.34, 0.5)
    return m, l, [span_box(-2.1, 2.1, 0.85, 0.0, 0.88), span_box(-1.45, 0.75, 0.73, 0.88, 1.45)]


# ---- Furgone chiuso (5 × 2 × 2,3 m).
def furgone():
    m = Mesh()
    extrude_y(m, CAR, [(-2.5, 0.32), (2.4, 0.32), (2.5, 0.5), (2.48, 0.95), (1.85, 1.25), (-2.5, 1.25)], 1.96)
    extrude_y(m, CAR, [(-2.5, 1.25), (1.85, 1.25), (1.25, 2.2), (1.0, 2.3), (-2.45, 2.3), (-2.5, 2.2)], 1.96)
    panel(m, VETRO, (1.85, 1.25), (1.25, 2.2), 1.7, (1, 0))
    side_poly(m, VETRO, [(0.6, 1.33), (1.68, 1.33), (1.22, 2.05), (0.6, 2.05)], 0.98)
    for s in (1, -1):
        xface(m, VETRO, -2.5 - STACCO, 0.38, 1.45, 2.0, yc=s * 0.47)                              # porte posteriori
    for x in (1.55, -1.45):
        axle(m, x, 1.0, 0.34, 0.22, hub=CHIARO)
        fender(m, CAR, x, 0.34, 0.38, 0.85, 1.02)
    m.box(SCURO, (0.12, 1.9, 0.18), center=(2.46, 0, 0.42))
    m.box(SCURO, (0.12, 1.9, 0.18), center=(-2.47, 0, 0.42))
    m.box(SCURO, (0.06, 0.9, 0.18), center=(2.47, 0, 0.75))
    for s in (1, -1):
        m.box(FARI, (0.08, 0.28, 0.16), center=(2.47, s * 0.75, 0.8))
    l = Mesh()
    obox(l, CAR, -2.5, 1.25, 0.98, 0.32, 2.3)
    obox(l, CAR, 1.25, 2.5, 0.98, 0.32, 1.25)
    face(l, VETRO, [(1.85, -0.98, 1.25), (1.85, 0.98, 1.25), (1.25, 0.98, 2.2), (1.25, -0.98, 2.2)], (1, 0, 0.5))
    side_poly(l, VETRO, [(1.25, 1.25), (1.85, 1.25), (1.25, 2.2)], 0.98, off=0.0)
    lod_wheels(l, [(1.55, 1.0, 0.34), (-1.45, 1.0, 0.34)], hub=CHIARO)
    xface(l, FARI, 2.52, 0.9, 0.72, 0.88)
    xface(l, SCURO, 2.52, 0.95, 0.34, 0.5)
    xface(l, SCURO, -2.52, 0.95, 0.34, 0.5)
    return m, l, [span_box(-2.5, 1.5, 1.0, 0.0, 2.3), span_box(1.5, 2.52, 1.0, 0.0, 1.3)]


# ---- Autobus extraurbano (11 × 2.5 × 3,1 m).
def autobus():
    m = Mesh()
    extrude_y(m, CAR, [(-5.5, 0.38), (5.4, 0.38), (5.5, 0.6), (5.5, 1.45), (5.3, 2.95), (5.15, 3.05), (-5.4, 3.05), (-5.5, 2.9)], 2.46)
    n, x0, x1 = 9, -4.95, 4.35
    step = (x1 - x0) / n
    for k in range(n):                                                                           # fila di finestrini
        a = x0 + k * step
        side_poly(m, VETRO, [(a, 1.55), (a + step - 0.1, 1.55), (a + step - 0.1, 2.5), (a, 2.5)], 1.23)
    side_poly(m, VETRO, [(4.5, 0.75), (5.15, 0.75), (5.15, 2.5), (4.5, 2.5)], 1.23)                 # porta anteriore
    panel(m, VETRO, (5.5, 1.45), (5.3, 2.95), 2.2, (1, 0), inset=0.12)
    xface(m, VETRO, -5.5 - STACCO, 0.9, 1.8, 2.6)
    for x in (3.3, -2.9):
        axle(m, x, 1.25, 0.5, 0.32)
        fender(m, SCURO, x, 0.5, 0.56, 1.1, 1.26, n=4, t=0.04)
    m.box(SCURO, (0.14, 2.4, 0.25), center=(5.47, 0, 0.52))
    m.box(SCURO, (0.14, 2.4, 0.25), center=(-5.47, 0, 0.52))
    for s in (1, -1):
        m.box(FARI, (0.08, 0.35, 0.16), center=(5.49, s * 0.85, 0.95))
        m.box(CHIARO, (1.2, 0.9, 0.08), center=(s * 2.6, 0, 3.07))                               # botole sul tetto
    l = Mesh()
    obox(l, CAR, -5.5, 5.5, 1.23, 0.38, 3.05)
    side_poly(l, VETRO, [(-4.95, 1.55), (5.15, 1.55), (5.15, 2.5), (-4.95, 2.5)], 1.23, off=0.02)
    xface(l, VETRO, 5.52, 1.1, 1.55, 2.8)
    xface(l, VETRO, -5.52, 0.9, 1.8, 2.6)
    lod_wheels(l, [(3.3, 1.25, 0.5), (-2.9, 1.25, 0.5)])
    xface(l, FARI, 5.52, 1.05, 0.87, 1.03)
    xface(l, SCURO, 5.52, 1.2, 0.4, 0.65)
    xface(l, SCURO, -5.52, 1.2, 0.4, 0.65)
    zface(l, CHIARO, -3.2, 3.2, 0.45, 3.07)
    return m, l, [span_box(-5.5, 5.5, 1.25, 0.0, 3.1)]


# ---- Fuoristrada a cinque porte degli osservatori (4,6 × 1,9 × 1,9 m), con i riquadri per la sigla.
def fuoristrada():
    m = Mesh()
    extrude_y(m, CAR, [(-2.2, 0.45), (2.15, 0.45), (2.25, 0.62), (2.25, 1.02), (2.15, 1.12), (0.95, 1.2), (-2.2, 1.2)], 1.84)
    extrude_y(m, CAR, [(-2.2, 1.2), (0.95, 1.2), (0.5, 1.8), (0.35, 1.85), (-2.1, 1.85), (-2.2, 1.7)], 1.72)
    panel(m, VETRO, (0.95, 1.2), (0.5, 1.8), 1.5, (1, 0))
    side_poly(m, VETRO, [(-0.25, 1.27), (0.8, 1.27), (0.46, 1.72), (-0.25, 1.72)], 0.86)
    side_poly(m, VETRO, [(-1.25, 1.27), (-0.35, 1.27), (-0.35, 1.72), (-1.25, 1.72)], 0.86)
    side_poly(m, VETRO, [(-2.05, 1.27), (-1.35, 1.27), (-1.35, 1.72), (-2.05, 1.72)], 0.86)
    xface(m, VETRO, -2.2 - STACCO, 0.65, 1.3, 1.68)
    side_poly(m, SIGLA, [(-0.35, 0.62), (0.75, 0.62), (0.75, 1.12), (-0.35, 1.12)], 0.92)           # riquadri: portiere e tetto
    zface(m, SIGLA, -1.6, -0.2, 0.55, 1.85 + STACCO)
    for x in (1.45, -1.3):
        axle(m, x, 0.95, 0.4, 0.27)
        fender(m, CAR, x, 0.4, 0.45, 0.8, 0.97)
    m.cylinder(GOMMA, 0.36, 0.36, 0.22, segs=12, center=(-2.42, 0, 1.0), R=rot_y(np.pi / 2))      # ruota di scorta
    m.box(SCURO, (0.14, 1.8, 0.2), center=(2.24, 0, 0.58))
    m.box(SCURO, (0.14, 1.8, 0.2), center=(-2.2, 0, 0.58))
    m.box(SCURO, (0.06, 0.9, 0.2), center=(2.24, 0, 0.94))
    for s in (1, -1):
        m.box(FARI, (0.08, 0.26, 0.16), center=(2.24, s * 0.65, 0.95))
        m.box(SCURO, (1.9, 0.12, 0.06), center=(0.05, s * 0.93, 0.42))                           # pedane
    strut(m, SCURO, (2.2, 0.8, 0.68), (2.2, 0.8, 2.0), 0.014, 0.008, segs=3)                      # antenna a frusta
    l = Mesh()
    obox(l, CAR, -2.2, 2.25, 0.92, 0.45, 1.2)
    obox(l, CAR, -2.2, 0.7, 0.86, 1.2, 1.85)
    side_poly(l, VETRO, [(-2.05, 1.27), (0.6, 1.27), (0.6, 1.72), (-2.05, 1.72)], 0.86, off=0.02)
    xface(l, VETRO, 0.72, 0.75, 1.27, 1.75)
    xface(l, VETRO, -2.22, 0.65, 1.3, 1.68)
    side_poly(l, SIGLA, [(-0.35, 0.62), (0.75, 0.62), (0.75, 1.12), (-0.35, 1.12)], 0.92, off=0.02)
    zface(l, SIGLA, -1.6, -0.2, 0.55, 1.87)
    lod_wheels(l, [(1.45, 0.95, 0.4), (-1.3, 0.95, 0.4)])
    xface(l, FARI, 2.27, 0.8, 0.87, 1.03)
    xface(l, SCURO, 2.27, 0.9, 0.48, 0.68)
    xface(l, SCURO, -2.22, 0.9, 0.48, 0.68)
    return m, l, [span_box(-2.4, 2.3, 0.95, 0.0, 1.2), span_box(-2.2, 0.75, 0.86, 1.2, 1.85)]


# ---- Trattore agricolo (4,2 × 2,1 × 2,8 m) e rimorchio (5 × 2,3 × 1,8 m, timone verso +x).
def trattore():
    m = Mesh()
    m.box(SCURO, (3.3, 0.5, 0.45), center=(0.2, 0, 0.75))                                        # motore e trasmissione
    extrude_y(m, CAR, [(0.0, 0.9), (2.0, 0.9), (2.05, 1.05), (2.0, 1.5), (0.0, 1.62)], 0.8)       # cofano
    m.box(SCURO, (0.06, 0.6, 0.4), center=(2.04, 0, 1.2))
    for s in (1, -1):
        m.box(FARI, (0.08, 0.16, 0.12), center=(2.06, s * 0.28, 1.4))
    m.box(SCURO, (0.25, 0.7, 0.3), center=(2.15, 0, 0.72))                                       # zavorre
    m.box(SCURO, (0.15, 1.5, 0.12), center=(1.35, 0, 0.45))                                      # assale anteriore
    axle(m, 1.35, 0.9, 0.45, 0.28, hub=CHIARO)
    fender(m, CAR, 1.35, 0.45, 0.5, 0.62, 0.9, 30, 150, n=3, t=0.04)
    axle(m, -1.0, 1.05, 0.8, 0.45, segs=16, hub=CHIARO)
    fender(m, CAR, -1.0, 0.8, 0.86, 0.55, 1.07, 10, 170, n=5)
    m.box(CAR, (1.5, 1.1, 0.5), center=(-0.75, 0, 1.2))                                          # cabina: base, vetri, montanti, tetto
    m.box(VETRO, (1.4, 1.2, 1.15), center=(-0.75, 0, 2.03))
    for sx in (1, -1):
        for sy in (1, -1):
            m.box(SCURO, (0.08, 0.08, 1.15), center=(-0.75 + sx * 0.7, sy * 0.6, 2.03))
    m.box(CAR, (1.7, 1.4, 0.12), center=(-0.75, 0, 2.66))
    m.cylinder(SCURO, 0.04, 0.04, 1.2, segs=5, center=(0.7, 0.32, 1.55))                          # scarico
    m.box(SCURO, (0.3, 0.3, 0.12), center=(-1.76, 0, 0.55))                                      # gancio
    l = Mesh()
    obox(l, SCURO, -1.5, 2.25, 0.25, 0.5, 0.95)
    obox(l, CAR, 0.0, 2.05, 0.4, 0.95, 1.55)
    obox(l, VETRO, -1.45, -0.05, 0.6, 0.95, 2.6)
    zface(l, CAR, -1.6, 0.1, 0.7, 2.7)
    for s in (1, -1):
        obox(l, GOMMA, -1.7, -0.3, 0.225, 0.0, 1.6, yc=s * 0.825)
    lod_wheels(l, [(1.35, 0.9, 0.45)])
    side_poly(l, CHIARO, [(-1.35, 0.45), (-0.65, 0.45), (-0.65, 1.15), (-1.35, 1.15)], 1.05, off=0.012)
    xface(l, FARI, 2.07, 0.36, 1.34, 1.46)
    return m, l, [span_box(-1.9, 2.28, 1.05, 0.0, 1.6), span_box(-1.6, 0.1, 0.7, 1.6, 2.72)]


def rimorchio():
    m = Mesh()
    m.box(SCURO, (3.6, 1.0, 0.2), center=(-0.5, 0, 0.8))                                         # telaio
    m.box(CAR, (4.0, 2.3, 0.08), center=(-0.5, 0, 0.94))                                         # pianale e sponde (cassone aperto)
    for s in (1, -1):
        m.box(CAR, (4.0, 0.06, 0.8), center=(-0.5, s * 1.12, 1.38))
        m.box(CAR, (0.06, 2.18, 0.8), center=(-0.5 + s * 1.97, 0, 1.38))
        for x in (-1.8, -0.5, 0.8):                                                              # costole delle sponde
            m.box(SCURO, (0.08, 0.04, 0.8), center=(x, s * 1.15, 1.38))
        strut(m, SCURO, (1.5, s * 0.45, 0.78), (2.4, 0, 0.6), 0.05, segs=4, caps=True)           # timone
    for x in (-0.2, -1.3):
        axle(m, x, 1.1, 0.45, 0.3)
    m.box(SCURO, (0.14, 0.14, 0.08), center=(2.43, 0, 0.6))                                      # occhione
    strut(m, SCURO, (1.95, 0, 0.62), (1.95, 0, 0.0), 0.03, segs=4)                                # piedino
    l = Mesh()
    obox(l, CAR, -2.5, 1.5, 1.15, 0.9, 1.78)
    obox(l, GOMMA, -1.7, 0.2, 1.1, 0.0, 0.9)
    obox(l, SCURO, 1.5, 2.5, 0.12, 0.5, 0.75)
    return m, l, [span_box(-2.5, 1.5, 1.15, 0.0, 1.78)]


# ---- Mezzo con antenna a traliccio (6 × 2,3 m, traliccio a 6 m): il disturbatore su mezzo.
def lattice(m, mat, cx, cy, h, z0, z1, bays=2):
    """Tronco di traliccio a sezione quadrata di mezzo lato h: quattro montanti, diagonali a zig-zag e cornice in cima."""
    c = [(cx + sx * h, cy + sy * h) for sx, sy in ((1, 1), (-1, 1), (-1, -1), (1, -1))]
    zs = np.linspace(z0, z1, bays + 1)
    for i in range(4):
        a, b = c[i], c[(i + 1) % 4]
        strut(m, mat, (*a, z0), (*a, z1), 0.025, segs=4)
        for k in range(bays):
            p, q = (a, b) if k % 2 == 0 else (b, a)
            strut(m, mat, (*p, zs[k]), (*q, zs[k + 1]), 0.015, segs=3)
        strut(m, mat, (*a, z1), (*b, z1), 0.02, segs=3)


def mezzo_antenna():
    m = Mesh()
    m.box(SCURO, (4.9, 0.8, 0.25), center=(-0.5, 0, 0.72))
    truck_cab(m, 1.0, 2.92, 1.05, 0.55, 1.5, 2.25, 0.55)
    axle(m, 2.0, 1.1, 0.42, 0.26)
    fender(m, CAR, 2.0, 0.42, 0.47, 0.9, 1.12, 15, 165)
    axle(m, -1.6, 1.15, 0.42, 0.45)
    for s in (1, -1):
        m.box(SCURO, (1.2, 0.48, 0.05), center=(-1.6, s * 0.9, 0.92))
        strut(m, SCURO, (-2.85, s * 1.05, 0.97), (-2.85, s * 1.05, 0.0), 0.05, segs=4)            # stabilizzatori
        m.box(SCURO, (0.3, 0.2, 0.04), center=(-2.85, s * 1.05, 0.02))
    m.box(CAR, (3.9, 2.3, 0.2), center=(-1.05, 0, 1.07))                                         # pianale
    m.box(CAR, (1.5, 2.1, 1.1), center=(0.1, 0, 1.72))                                           # cabina degli apparati
    m.box(CHIARO, (0.5, 0.5, 0.15), center=(0.1, 0.5, 2.34))
    m.box(SCURO, (0.8, 1.0, 0.6), center=(-2.5, 0, 1.47))                                        # generatore
    X = -1.5
    for h, z0, z1 in ((0.25, 1.17, 3.0), (0.18, 2.8, 4.6), (0.11, 4.4, 6.0)):                      # traliccio telescopico
        lattice(m, SCURO, X, 0, h, z0, z1)
    strut(m, SCURO, (X, -0.8, 5.9), (X, 0.8, 5.9), 0.025, segs=4, caps=True)                      # traversa con due dipoli
    for s in (1, -1):
        strut(m, CHIARO, (X, s * 0.8, 5.5), (X, s * 0.8, 6.3), 0.03, segs=4, caps=True)
    m.box(CHIARO, (0.08, 0.5, 0.7), center=(X + 0.2, 0, 5.3))                                    # pannello direttivo
    l = Mesh()
    lod_cab(l, 1.0, 2.92, 1.05, 0.55, 1.5, 2.25)
    obox(l, CAR, -3.0, 0.9, 1.15, 0.6, 1.17)
    obox(l, CAR, -0.65, 0.85, 1.05, 1.17, 2.27)
    lod_wheels(l, [(2.0, 1.1, 0.42), (-1.6, 1.15, 0.42)])
    obox(l, SCURO, X - 0.18, X + 0.18, 0.18, 1.17, 6.0)
    for s in (1, -1):
        xface(l, CHIARO, s * 0.001 + X + s * 0.2, 0.8, 5.2, 6.1)
    return m, l, [span_box(-3.0, 0.9, 1.15, 0.0, 2.3), span_box(0.9, 3.0, 1.05, 0.0, 2.25), cyl_shape((X, 0, 4.15), 0.3, 1.9)]


# ---- Apparati a terra.
def tripod(m, mat, c, r, h, leg=0.02):
    for k in range(3):
        a = np.pi / 6 + k * 2 * np.pi / 3
        strut(m, mat, (c[0] + r * np.cos(a), c[1] + r * np.sin(a), 0), (c[0], c[1], h), leg, segs=4)


def disturbatore():
    """Cassa su treppiede con antenne a frusta e un pannello direttivo verso +x; accanto, un telo mimetico abbozzato."""
    rng = np.random.default_rng(505)
    m = Mesh()
    tripod(m, SCURO, (0, 0), 0.6, 1.05, leg=0.025)
    m.box(SCURO, (0.5, 0.42, 0.4), center=(0, 0, 1.2))
    m.box(CHIARO, (0.42, 0.34, 0.03), center=(0, 0, 1.415))
    strut(m, SCURO, (0, 0, 1.4), (0, 0, 2.05), 0.025, segs=4)
    m.box(CHIARO, (0.05, 0.56, 0.62), center=(0.07, 0, 2.1))                                     # pannello direttivo
    for sy in (1, -1):
        for sz in (1, -1):
            m.box(SCURO, (0.04, 0.2, 0.2), center=(0.11, sy * 0.14, 2.1 + sz * 0.15))             # elementi del pannello
    for x, y in ((-0.2, 0.16), (-0.2, -0.16), (0.2, 0.0)):                                       # fruste
        strut(m, SCURO, (x, y, 1.4), (x, y, 2.5), 0.014, 0.006, segs=3)
    m.box(SCURO, (0.4, 0.28, 0.25), center=(-0.3, 0, 0.125))                                     # batteria
    m.cone(MIMETICO, 0.72, 0.5, segs=7, center=(0.1, 1.15, 0), jitter=0.25, rng=rng)             # telo mimetico
    m.cone(MIMETICO, 0.5, 0.34, segs=6, center=(-0.25, 1.45, 0), jitter=0.25, rng=rng)
    return m, None, [span_box(-0.3, 0.3, 0.3, 0.0, 2.45)]


def goniometro():
    """Palo strallato di 8 m con una schiera circolare di otto dipoli in cima e una cassa alla base."""
    m = Mesh()
    m.cylinder(CHIARO, 0.05, 0.04, 7.75, segs=6)
    for k in range(3):                                                                           # stralli a due quote
        a = np.pi / 2 + k * 2 * np.pi / 3
        g = (3.4 * np.cos(a), 3.4 * np.sin(a), 0.0)
        for z in (4.0, 7.0):
            strut(m, SCURO, g, (0, 0, z), 0.012, segs=3)
        m.box(SCURO, (0.2, 0.2, 0.12), center=(g[0], g[1], 0.06))                                # picchetti
    m.cylinder(SCURO, 0.1, 0.1, 0.12, segs=8, center=(0, 0, 7.64))
    for k in range(8):                                                                           # schiera circolare
        a = k * np.pi / 4
        p = (0.7 * np.cos(a), 0.7 * np.sin(a))
        strut(m, SCURO, (0, 0, 7.7), (*p, 7.7), 0.015, segs=3)
        strut(m, CHIARO, (*p, 7.2), (*p, 8.2), 0.02, segs=3, caps=True)
    m.box(SCURO, (0.6, 0.4, 0.5), center=(0.45, 0, 0.25))
    m.box(CHIARO, (0.5, 0.3, 0.03), center=(0.45, 0, 0.515))
    return m, None, [cyl_shape((0, 0, 4.1), 0.15, 4.1), span_box(0.15, 0.75, 0.2, 0.0, 0.5)]


def postazione_droni():
    """Telo teso su quattro pali (alto verso +x), due casse, un tavolo col comando e un drone, un'antenna su treppiede."""
    m = Mesh()
    xs, ys = (-1.6, 0.0, 1.6), (-1.35, 0.0, 1.35)
    G = np.array([[(x, y, 1.75 + 0.25 * x / 1.6 - (0.1 if (x == 0 or y == 0) else 0.0) - (0.06 if (x == 0 and y == 0) else 0.0)) for y in ys] for x in xs])
    for i in range(2):
        for j in range(2):
            q = [G[i, j], G[i + 1, j], G[i + 1, j + 1], G[i, j + 1]]
            m.add(MIMETICO, q, [(0, 1, 2), (0, 2, 3)])                                           # sopra
            m.add(MIMETICO, q, [(2, 1, 0), (3, 2, 0)])                                           # sotto
    for sx in (1, -1):
        for sy in (1, -1):
            top = (sx * 1.6, sy * 1.35, 1.75 + sx * 0.25)
            strut(m, SCURO, (top[0], top[1], 0), top, 0.03, segs=4)                              # pali e tiranti
            strut(m, SCURO, top, (sx * 1.95, sy * 1.5, 0), 0.012, segs=3)
    m.box(SCURO, (0.9, 0.5, 0.4), center=(-0.9, 0.6, 0.2))                                       # casse
    m.box(CHIARO, (0.9, 0.5, 0.03), center=(-0.9, 0.6, 0.415))
    m.box(SCURO, (0.7, 0.45, 0.35), center=(-0.95, -0.2, 0.175))
    m.box(CHIARO, (1.0, 0.6, 0.04), center=(0.4, -0.5, 0.75))                                    # tavolo
    for sx in (1, -1):
        for sy in (1, -1):
            strut(m, SCURO, (0.4 + sx * 0.45, -0.5 + sy * 0.25, 0), (0.4 + sx * 0.45, -0.5 + sy * 0.25, 0.73), 0.015, segs=3)
    m.box(SCURO, (0.3, 0.22, 0.1), center=(0.15, -0.5, 0.82))                                    # comando
    m.box(SCURO, (0.14, 0.14, 0.05), center=(0.62, -0.5, 0.8))                                   # drone: corpo e bracci
    for a in (np.pi / 4, -np.pi / 4):
        d = np.array([np.cos(a), np.sin(a), 0]) * 0.17
        strut(m, SCURO, np.array([0.62, -0.5, 0.81]) - d, np.array([0.62, -0.5, 0.81]) + d, 0.012, segs=3, caps=True)
    c = (1.85, 1.0)                                                                              # antenna su treppiede
    tripod(m, SCURO, c, 0.3, 1.0)
    strut(m, CHIARO, (*c, 0.95), (*c, 1.85), 0.02, segs=4, caps=True)
    m.box(CHIARO, (0.04, 0.3, 0.3), center=(c[0] + 0.05, c[1], 1.6))
    return m, None, [span_box(-1.6, 1.6, 1.35, 0.0, 2.0)]


# ---- Persone (1,75 m): volumi smussati, abiti civili; rivolte verso +x.
def limb(m, mat, pts, radii, segs=5):
    """Arto come tubo morbido fra i punti dati (anca, ginocchio, caviglia), con un anello per punto."""
    P = [np.asarray(p, float) for p in pts]
    a = np.linspace(0, 2 * np.pi, segs, endpoint=False)
    rings = []
    for i, p in enumerate(P):
        R = frame(P[min(i + 1, len(P) - 1)] - P[max(i - 1, 0)])
        rings.append(p + radii[i] * (np.outer(np.cos(a), R[:, 0]) + np.outer(np.sin(a), R[:, 1])))
    loft(m, mat, rings)


def persona(gambe, braccia, scarpe):
    """gambe e braccia: per lato (sinistro y > 0, destro y < 0) gli angoli in gradi dei due segmenti dalla verticale
    verso +x; scarpe: il beccheggio del piede (positivo = punta in giù)."""
    m = Mesh()
    a = np.linspace(0, 2 * np.pi, 8, endpoint=False)
    ring = lambda z, rx, ry: np.column_stack([rx * np.cos(a), ry * np.sin(a), np.full(8, z)])
    down = lambda deg: np.array([np.sin(np.radians(deg)), 0.0, -np.cos(np.radians(deg))])
    loft(m, SOTTO, [ring(0.82, 0.09, 0.13), ring(0.92, 0.115, 0.17), ring(1.03, 0.11, 0.165)])     # bacino
    loft(m, SOPRA, [ring(1.0, 0.115, 0.172), ring(1.28, 0.125, 0.19), ring(1.43, 0.11, 0.2), ring(1.51, 0.055, 0.06)])   # busto
    m.blob(PELLE, (0.095, 0.082, 0.12), center=(0.01, 0, 1.63), rings=4, segs=6, bumps=0.0)       # testa
    for s, (th, sh), pitch, (up, fo) in ((1, gambe[0], scarpe[0], braccia[0]), (-1, gambe[1], scarpe[1], braccia[1])):
        hip = np.array([0.0, s * 0.09, 0.88])
        knee = hip + 0.42 * down(th)
        ankle = knee + 0.40 * down(sh)
        limb(m, SOTTO, [hip, knee, ankle], [0.08, 0.058, 0.042])
        R = rot_y(np.radians(pitch))
        m.box(SCARPE, (0.27, 0.1, 0.08), center=ankle + R @ np.array([0.06, 0, -0.02]), R=R)
        sho = np.array([0.0, s * 0.235, 1.40])
        elb = sho + 0.28 * down(up)
        wri = elb + 0.26 * down(fo)
        limb(m, SOPRA, [sho, elb, wri], [0.05, 0.04, 0.033])
        strut(m, PELLE, wri, wri + 0.09 * down(fo), 0.035, 0.028, segs=4, caps=True)              # mano
    lo, _ = m.bounds()                                                                           # piedi a terra
    shift(m, (0, 0, -lo[2]))
    return m, None, []


PASSO = dict(gambe=((25, 8), (-12, -42)), braccia=((-20, -8), (22, 40)), scarpe=(-12, 32))


def persona_ferma():
    return persona(((0, 0), (0, 0)), ((0, 6), (0, 6)), (0, 0))


def persona_cammina_a():
    return persona(**PASSO)


def persona_cammina_b():
    return persona(**{k: v[::-1] for k, v in PASSO.items()})


# ---- Scrittura.
def shift(m, d):
    d = np.asarray(d, float)
    for P, N, I in m.sections.values():
        for i in range(len(P)):
            P[i] = P[i] + d


# ---- Mezzi da combattimento e posizioni campali (design/01 §4): classi di fantasia, nessuna copia di mezzi veri.
# Hanno un muso (+x), una carrozzeria che prende i colori del lato, e forme abbastanza diverse da riconoscersi
# dall'alto: è ciò che serve al pilota. Le parti per il calcolo del colpo sono in parts.py, con le stesse misure.
def tracks(m, l, x0, x1, y_in, w, h=0.95, wheels=6):
    """Due cingoli: nastro con le estremità smussate e ruote portanti; nel LOD una scatola di gomma per lato."""
    for s in (1, -1):
        yc = s * (y_in + w / 2)
        extrude_y(m, GOMMA, [(x0 + 0.35, 0.0), (x1 - 0.35, 0.0), (x1, 0.35), (x1, h - 0.2), (x1 - 0.25, h), (x0 + 0.25, h), (x0, h - 0.2), (x0, 0.35)], w, yc)
        for k in range(wheels):
            x = x0 + 0.5 + k * (x1 - x0 - 1.0) / (wheels - 1)
            m.cylinder(SCURO, 0.3, 0.3, 0.04, segs=10, center=(x, s * (y_in + w) + (0 if s > 0 else -0.04), 0.36), R=rot_x(-np.pi / 2))
        obox(l, GOMMA, x0, x1, w / 2, 0.0, h, yc)


def barrel(m, l, p0, p1, r, mat=SCURO):
    """Canna: tubo con il freno di bocca; nel LOD una scatola sottile."""
    strut(m, mat, p0, p1, r, r * 0.85, segs=8, caps=True)
    d = (np.asarray(p1, float) - np.asarray(p0, float))
    d /= np.linalg.norm(d)
    strut(m, mat, np.asarray(p1) - d * 0.35, p1, r * 1.5, segs=8, caps=True)
    obox(l, mat, p0[0], p1[0], r * 1.2, min(p0[2], p1[2]) - r, max(p0[2], p1[2]) + r, p0[1])


def carro():
    """Carro da combattimento: scafo basso su cingoli, torre grande, canna lunga."""
    m, l = Mesh(), Mesh()
    tracks(m, l, -3.3, 3.3, 1.17, 0.55)
    extrude_y(m, CAR, [(-3.3, 0.5), (3.0, 0.5), (3.4, 0.95), (2.2, 1.35), (-3.3, 1.35)], 2.3)
    for s in (1, -1):
        m.box(CAR, (6.3, 0.55, 0.10), center=(-0.05, s * 1.445, 1.0))                     # parafanghi sopra i cingoli
        m.box(SCURO, (1.6, 0.5, 0.28), center=(-1.6, s * 1.42, 1.19))                      # cassette sui parafanghi
    zface(m, SCURO, -3.2, -1.4, 0.95, 1.35 + STACCO)                                        # griglie del vano motore
    extrude_y(m, CAR, [(-1.9, 1.35), (1.2, 1.35), (1.55, 1.7), (1.0, 2.15), (-1.7, 2.15), (-2.1, 1.8)], 2.2)
    for s in (1, -1):
        extrude_y(m, CAR, [(-1.5, 1.4), (0.9, 1.4), (0.6, 2.05), (-1.3, 2.05)], 0.28, s * 1.24)   # fianchi della torre
    m.cylinder(SCURO, 0.36, 0.33, 0.24, segs=10, center=(-0.5, 0.5, 2.15))
    m.box(SCURO, (0.5, 0.35, 0.3), center=(0.2, -0.55, 2.3))                                 # ottica
    barrel(m, l, (1.45, 0, 1.78), (6.3, 0, 1.82), 0.085)
    strut(m, SCURO, (-1.8, -0.9, 2.15), (-1.8, -0.9, 3.6), 0.014, 0.008, segs=3)
    obox(l, CAR, -3.3, 3.4, 1.15, 0.5, 1.35)
    obox(l, CAR, -2.0, 1.5, 1.2, 1.35, 2.15)
    return m, l, [span_box(-3.3, 3.4, 1.72, 0.0, 1.35), span_box(-2.0, 1.5, 1.25, 1.35, 2.15)]


def vci():
    """Veicolo da combattimento della fanteria: scafo alto a cuneo, torretta piccola, cannoncino."""
    m, l = Mesh(), Mesh()
    tracks(m, l, -3.2, 3.1, 1.0, 0.45, h=0.9)
    extrude_y(m, CAR, [(-3.2, 0.45), (2.7, 0.45), (3.3, 1.0), (1.6, 1.85), (-3.2, 1.85)], 1.98)
    for s in (1, -1):
        m.box(CAR, (6.2, 0.47, 0.08), center=(-0.05, s * 1.225, 0.94))
        m.box(FARI, (0.08, 0.26, 0.16), center=(3.12, s * 0.7, 1.05))
    xface(m, SCURO, -3.2 - STACCO, 0.6, 0.7, 1.7)                                           # portellone posteriore
    zface(m, SCURO, 1.7, 2.6, 0.5, 1.45)
    extrude_y(m, CAR, [(-0.9, 1.85), (0.9, 1.85), (1.1, 2.1), (0.7, 2.45), (-0.8, 2.45), (-1.0, 2.2)], 1.5)
    barrel(m, l, (1.0, 0, 2.15), (3.5, 0, 2.2), 0.045)
    m.box(SCURO, (0.4, 0.3, 0.25), center=(0.0, 0.45, 2.57))
    strut(m, SCURO, (-2.9, 0.8, 1.85), (-2.9, 0.8, 3.3), 0.014, 0.008, segs=3)
    obox(l, CAR, -3.2, 3.3, 0.99, 0.45, 1.85)
    obox(l, CAR, -1.0, 1.1, 0.75, 1.85, 2.45)
    xface(l, FARI, 3.32, 0.85, 0.97, 1.13)
    return m, l, [span_box(-3.2, 3.3, 1.45, 0.0, 1.85), span_box(-1.0, 1.1, 0.75, 1.85, 2.45)]


def blindato_8x8():
    """Trasporto truppe ruotato a otto ruote: scafo a barca, torretta comandata a distanza."""
    m, l = Mesh(), Mesh()
    extrude_y(m, CAR, [(-3.7, 0.75), (3.0, 0.75), (3.9, 1.35), (3.3, 1.95), (1.9, 2.4), (-3.7, 2.4)], 2.3)
    extrude_y(m, CAR, [(-3.6, 0.5), (3.1, 0.5), (3.0, 0.75), (-3.7, 0.75)], 1.5)
    for x in (2.55, 1.05, -0.9, -2.4):
        axle(m, x, 1.4, 0.58, 0.42, segs=14)
    for s in (1, -1):
        m.box(CAR, (7.0, 0.5, 0.08), center=(-0.1, s * 1.18, 1.3))
        m.box(FARI, (0.08, 0.26, 0.16), center=(3.72, s * 0.8, 1.42))
        side_poly(m, SCURO, [(-3.0, 1.5), (-1.8, 1.5), (-1.8, 2.2), (-3.0, 2.2)], 1.15)
    panel(m, VETRO, (3.3, 1.95), (1.9, 2.4), 1.6, (1, 1), inset=0.2)
    xface(m, SCURO, -3.7 - STACCO, 0.7, 0.9, 2.2)
    m.box(SCURO, (0.9, 0.8, 0.45), center=(0.3, 0, 2.63))
    barrel(m, l, (0.7, 0, 2.7), (2.3, 0, 2.72), 0.035)
    strut(m, SCURO, (-3.4, 0.95, 2.4), (-3.4, 0.95, 3.9), 0.014, 0.008, segs=3)
    obox(l, CAR, -3.7, 3.9, 1.15, 0.5, 2.4)
    lod_wheels(l, [(2.55, 1.4, 0.58), (1.05, 1.4, 0.58), (-0.9, 1.4, 0.58), (-2.4, 1.4, 0.58)])
    xface(l, FARI, 3.92, 0.95, 1.34, 1.5)
    xface(l, VETRO, 2.6, 0.8, 2.0, 2.38)
    return m, l, [span_box(-3.7, 3.9, 1.4, 0.0, 2.4)]


def tattico_4x4():
    """Veicolo tattico leggero: 4x4 squadrato, cabina a spigoli, pianale corto con il telo."""
    m, l = Mesh(), Mesh()
    extrude_y(m, CAR, [(-2.5, 0.6), (2.3, 0.6), (2.5, 0.85), (2.5, 1.25), (1.2, 1.35), (-2.5, 1.35)], 2.1)
    extrude_y(m, CAR, [(-0.9, 1.35), (1.2, 1.35), (0.85, 2.05), (-0.9, 2.05)], 2.0)
    extrude_y(m, TELONE, [(-2.5, 1.35), (-0.9, 1.35), (-0.9, 2.0), (-2.4, 2.0)], 2.02)
    panel(m, VETRO, (1.2, 1.35), (0.85, 2.05), 1.7, (1, 0))
    side_poly(m, VETRO, [(-0.7, 1.45), (0.95, 1.45), (0.7, 1.95), (-0.7, 1.95)], 1.0)
    for x in (1.55, -1.5):
        axle(m, x, 1.12, 0.5, 0.32)
        fender(m, CAR, x, 0.5, 0.56, 0.95, 1.14)
    for s in (1, -1):
        m.box(FARI, (0.08, 0.28, 0.18), center=(2.5, s * 0.75, 1.05))
    m.box(SCURO, (0.16, 2.1, 0.22), center=(2.5, 0, 0.7))
    m.cylinder(SCURO, 0.4, 0.4, 0.1, segs=10, center=(0.0, 0, 2.05))                       # botola sul tetto
    strut(m, SCURO, (-0.8, 0.9, 2.05), (-0.8, 0.9, 3.3), 0.014, 0.008, segs=3)
    obox(l, CAR, -2.5, 2.5, 1.05, 0.6, 1.35)
    obox(l, CAR, -0.9, 1.0, 1.0, 1.35, 2.05)
    obox(l, TELONE, -2.5, -0.9, 1.0, 1.35, 2.0)
    side_poly(l, VETRO, [(-0.7, 1.45), (0.8, 1.45), (0.8, 1.95), (-0.7, 1.95)], 1.0, off=0.02)
    lod_wheels(l, [(1.55, 1.12, 0.5), (-1.5, 1.12, 0.5)])
    xface(l, FARI, 2.52, 0.9, 0.96, 1.14)
    xface(l, SCURO, 2.52, 1.0, 0.6, 0.8)
    return m, l, [span_box(-2.5, 2.5, 1.12, 0.0, 1.35), span_box(-2.5, 1.0, 1.0, 1.35, 2.05)]


def semovente():
    """Obice semovente: scafo cingolato, grande torre squadrata arretrata, canna molto lunga."""
    m, l = Mesh(), Mesh()
    tracks(m, l, -3.6, 3.4, 1.1, 0.5, wheels=7)
    extrude_y(m, CAR, [(-3.6, 0.5), (3.1, 0.5), (3.5, 0.95), (2.4, 1.45), (-3.6, 1.45)], 2.18)
    for s in (1, -1):
        m.box(CAR, (6.8, 0.52, 0.08), center=(-0.1, s * 1.35, 1.0))
    zface(m, SCURO, 1.3, 2.3, 0.8, 1.45 + STACCO)
    extrude_y(m, CAR, [(-3.3, 1.45), (0.6, 1.45), (0.9, 1.9), (0.6, 3.0), (-3.3, 3.0)], 2.6)
    xface(m, SCURO, -3.3 - STACCO, 0.7, 1.6, 2.8)
    m.cylinder(SCURO, 0.36, 0.33, 0.22, segs=10, center=(-1.0, 0.7, 3.0))
    barrel(m, l, (0.85, 0, 2.35), (7.6, 0, 2.9), 0.105)
    strut(m, SCURO, (-3.1, -1.1, 3.0), (-3.1, -1.1, 4.3), 0.014, 0.008, segs=3)
    obox(l, CAR, -3.6, 3.5, 1.09, 0.5, 1.45)
    obox(l, CAR, -3.3, 0.9, 1.3, 1.45, 3.0)
    return m, l, [span_box(-3.6, 3.5, 1.6, 0.0, 1.45), span_box(-3.3, 0.9, 1.3, 1.45, 3.0)]


def lanciarazzi():
    """Lanciarazzi multiplo su autocarro a sei ruote: cabina avanzata, fascio di tubi orientabile dietro."""
    m, l = Mesh(), Mesh()
    m.box(SCURO, (8.4, 1.1, 0.4), center=(0.0, 0, 1.05))
    truck_cab(m, 2.0, 4.3, 1.22, 0.9, 1.75, 2.7, 0.5)
    for x in (3.3, -1.3, -2.9):
        axle(m, x, 1.25, 0.6, 0.36, segs=14)
    m.box(CAR, (1.2, 2.3, 1.3), center=(1.1, 0, 1.9))                                      # cassone degli apparati
    m.cylinder(SCURO, 0.7, 0.7, 0.35, segs=12, center=(-1.9, 0, 1.25))                     # ralla
    R = rot_y(-np.radians(22))
    m.box(SCURO, (4.4, 2.2, 1.15), center=(-1.6, 0, 2.55), R=R)                            # fascio dei tubi
    for iy in range(5):
        for iz in range(2):
            c = np.array([2.21, -0.88 + iy * 0.44, -0.28 + iz * 0.56]) @ R.T + np.array([-1.6, 0, 2.55])
            m.cylinder(GOMMA, 0.16, 0.16, 0.03, segs=8, center=c, R=R @ rot_y(np.pi / 2))
    for s in (1, -1):
        m.box(FARI, (0.08, 0.28, 0.18), center=(4.32, s * 0.85, 1.25))
    obox(l, CAR, 2.0, 4.3, 1.22, 0.9, 2.7)
    obox(l, CAR, 0.5, 1.7, 1.15, 1.25, 2.55)
    obox(l, SCURO, -4.1, 2.0, 0.55, 0.85, 1.25)
    obox(l, SCURO, -3.7, 0.5, 1.1, 1.6, 3.6)
    lod_wheels(l, [(3.3, 1.25, 0.6), (-1.3, 1.25, 0.6), (-2.9, 1.25, 0.6)])
    xface(l, FARI, 4.33, 1.0, 1.16, 1.34)
    xface(l, VETRO, 4.33, 1.0, 1.85, 2.5)
    return m, l, [span_box(-4.2, 4.3, 1.25, 0.0, 1.25), span_box(2.0, 4.3, 1.22, 1.25, 2.7), span_box(-3.8, 1.7, 1.15, 1.25, 3.6)]


def difesa_aerea():
    """Mezzo di difesa aerea: scafo cingolato, torre con il radar a piatto e due contenitori ai lati."""
    m, l = Mesh(), Mesh()
    tracks(m, l, -3.2, 3.2, 1.05, 0.5)
    extrude_y(m, CAR, [(-3.2, 0.5), (2.9, 0.5), (3.3, 0.95), (2.4, 1.5), (-3.2, 1.5)], 2.08)
    for s in (1, -1):
        m.box(CAR, (6.2, 0.52, 0.08), center=(-0.05, s * 1.3, 1.0))
    extrude_y(m, CAR, [(-1.5, 1.5), (1.3, 1.5), (1.5, 1.9), (1.1, 2.5), (-1.5, 2.5)], 1.7)
    for s in (1, -1):
        m.box(SCURO, (2.6, 0.55, 0.55), center=(0.1, s * 1.2, 2.25), R=rot_y(-np.radians(18)))   # contenitori
    strut(m, SCURO, (-1.0, 0, 2.5), (-1.0, 0, 3.5), 0.09, segs=6, caps=True)
    m.cylinder(CHIARO, 0.95, 0.95, 0.12, segs=14, center=(-1.0, 0, 3.5), R=rot_y(np.radians(70)))    # radar
    m.box(SCURO, (0.5, 0.4, 0.35), center=(1.0, 0, 2.68))
    strut(m, SCURO, (-2.9, 0.9, 1.5), (-2.9, 0.9, 3.0), 0.014, 0.008, segs=3)
    obox(l, CAR, -3.2, 3.3, 1.04, 0.5, 1.5)
    obox(l, CAR, -1.5, 1.5, 0.85, 1.5, 2.5)
    obox(l, SCURO, -1.2, 1.4, 1.5, 1.9, 2.6)
    obox(l, CHIARO, -1.5, -0.9, 0.9, 2.6, 4.4)
    return m, l, [span_box(-3.2, 3.3, 1.55, 0.0, 1.5), span_box(-1.5, 1.5, 1.5, 1.5, 2.6), span_box(-1.5, -0.6, 0.9, 2.6, 4.4)]


def obice_trainato():
    """Obice trainato in batteria: canna lunga, culla, scudo, due ruote, code divaricate, casse di colpi accanto."""
    m = Mesh()
    axle(m, 0.0, 1.05, 0.55, 0.28)
    m.box(SCURO, (1.2, 0.9, 0.5), center=(0.0, 0, 0.95))                                    # affusto
    m.box(CAR, (0.12, 2.0, 1.3), center=(0.75, 0, 1.25))                                    # scudo
    strut(m, SCURO, (-1.0, 0, 1.25), (5.4, 0, 2.1), 0.1, 0.085, segs=8, caps=True)
    strut(m, SCURO, (5.0, 0, 2.05), (5.4, 0, 2.1), 0.15, segs=8, caps=True)
    for s in (1, -1):
        strut(m, SCURO, (-0.4, s * 0.4, 0.7), (-4.2, s * 1.9, 0.12), 0.09, segs=6, caps=True)   # code
        m.box(SCURO, (0.5, 0.5, 0.08), center=(-4.2, s * 1.9, 0.04))
    for k in range(3):
        m.box(MIMETICO, (0.9, 0.5, 0.4), center=(-1.6 - k * 0.2, 2.6 + 0.0 * k, 0.2 + 0.4 * k))    # casse
    return m, None, [span_box(-4.3, 1.0, 2.0, 0.0, 1.3), span_box(-1.0, 5.4, 0.2, 1.1, 2.2)]


def trincea():
    """Posizione campale: due parapetti di terra a zig-zag con un tratto coperto e una postazione."""
    m = Mesh()
    berm = [(-1.1, 0.0), (1.1, 0.0), (0.45, 0.95), (-0.45, 0.95)]
    for x, y, yaw in ((-4.5, 1.2, 0.25), (-4.5, -1.2, 0.25), (0.0, 1.5, -0.2), (0.0, -0.9, -0.2), (4.5, 1.1, 0.3), (4.5, -1.3, 0.3)):
        m.prism(MIMETICO, berm, 4.8, center=(x, y, 0), yaw=yaw)
    m.box(TELONE, (3.4, 2.6, 0.18), center=(0.2, 0.3, 1.05), R=rot_y(0.05))                 # tratto coperto
    for sx in (-1.3, 1.6):
        for sy in (-0.7, 1.3):
            strut(m, SCURO, (0.2 + sx, 0.3 + sy - 0.3, 0.0), (0.2 + sx, 0.3 + sy - 0.3, 1.0), 0.06, segs=5)
    m.box(MIMETICO, (1.4, 1.2, 0.7), center=(5.6, 0.0, 0.35))                               # postazione avanzata
    m.box(SCURO, (0.9, 0.12, 0.12), center=(6.1, 0.0, 0.78))
    for k in range(4):
        m.box(MIMETICO, (0.8, 0.45, 0.35), center=(-5.8 + 0.1 * k, -0.1, 0.18 + 0.36 * (k % 2)))
    return m, None, [span_box(-7.0, 7.0, 2.3, 0.0, 0.95)]


def ricovero():
    """Ricovero interrato: tetto di tronchi coperto di terra, ingresso, sacchi, un'antenna."""
    m = Mesh()
    m.prism(MIMETICO, [(-2.6, 0.0), (2.6, 0.0), (1.7, 1.5), (-1.7, 1.5)], 6.0, center=(0, 0, 0))
    m.box(SCURO, (6.2, 3.2, 0.22), center=(0, 0, 1.55))                                     # tronchi del tetto
    m.box(MIMETICO, (5.6, 2.8, 0.35), center=(0, 0, 1.83))                                  # terra sopra
    m.box(SCURO, (0.5, 1.0, 1.2), center=(3.05, 0.6, 0.6))                                  # ingresso
    for k in range(5):
        m.box(TELONE, (0.6, 0.35, 0.22), center=(3.5, -0.9 + 0.36 * (k % 3), 0.11 + 0.22 * (k // 3)))
    strut(m, SCURO, (-2.4, 1.0, 1.9), (-2.4, 1.0, 4.4), 0.03, 0.012, segs=4)
    return m, None, [span_box(-3.0, 3.0, 2.6, 0.0, 1.5), span_box(-3.1, 3.1, 1.6, 1.5, 2.0)]


# nome: (tipo, funzione, misure attese l × w × h in metri o None se libere, centrare sull'ingombro)
MODELS = {
    'autocarro': ('mezzo', autocarro, (7.5, 2.5, 3.2), True),
    'autocisterna': ('mezzo', autocisterna, (7.5, 2.5, 3.2), True),
    'auto': ('mezzo', auto, (4.2, 1.7, 1.45), True),
    'furgone': ('mezzo', furgone, (5.0, 2.0, 2.3), True),
    'trattore': ('mezzo', trattore, (4.2, 2.1, 2.8), True),
    'rimorchio': ('mezzo', rimorchio, (5.0, 2.3, 1.8), True),
    'autobus': ('mezzo', autobus, (11.0, 2.5, 3.1), True),
    'fuoristrada': ('mezzo', fuoristrada, (4.6, 1.9, 1.9), True),
    'mezzo_antenna': ('mezzo', mezzo_antenna, (6.0, 2.3, 6.0), True),
    'disturbatore': ('apparato', disturbatore, (None, None, 2.5), True),
    'goniometro': ('apparato', goniometro, (None, None, 8.0), False),
    'postazione_droni': ('apparato', postazione_droni, (4.0, 3.0, 2.0), True),
    'carro': ('mezzo', carro, (None, None, None), True),
    'vci': ('mezzo', vci, (None, None, None), True),
    'blindato_8x8': ('mezzo', blindato_8x8, (None, None, None), True),
    'tattico_4x4': ('mezzo', tattico_4x4, (None, None, None), True),
    'semovente': ('mezzo', semovente, (None, None, None), True),
    'lanciarazzi': ('mezzo', lanciarazzi, (None, None, None), True),
    'difesa_aerea': ('mezzo', difesa_aerea, (None, None, None), True),
    'obice_trainato': ('posizione', obice_trainato, (None, None, None), True),
    'trincea': ('posizione', trincea, (None, None, None), True),
    'ricovero': ('posizione', ricovero, (None, None, None), True),
    'persona_ferma': ('persona', persona_ferma, (None, None, 1.75), False),
    'persona_cammina_a': ('persona', persona_cammina_a, (None, None, 1.75), False),
    'persona_cammina_b': ('persona', persona_cammina_b, (None, None, 1.75), False),
}


def build():
    os.makedirs(OUT, exist_ok=True)
    dims, coll, errori = {}, {}, []
    for name, (kind, fn, attese, centra) in MODELS.items():
        m, lod, shapes = fn()
        lo, hi = m.bounds()
        d = np.array([-(lo[0] + hi[0]) / 2, -(lo[1] + hi[1]) / 2, -lo[2]]) if centra else np.array([0, 0, -lo[2]])
        for x in (m, lod):
            if x is not None:
                shift(x, d)
        for s in shapes:
            s['centro'] = [round(float(c + dd), 4) for c, dd in zip(s['centro'], d)]
            s['mezze'] = [round(float(v), 4) for v in s['mezze']]
        lo, hi = m.bounds()
        size = hi - lo
        mats = sorted(k for k, s in m.sections.items() if s[2])
        m.write_glb(f'{OUT}/{name}.glb', name)
        dims[name] = {'tipo': kind, 'l': round(float(size[0]), 3), 'w': round(float(size[1]), 3), 'h': round(float(size[2]), 3),
                      'triangoli': m.triangles(), 'materiali': mats}
        if shapes:
            coll[f'SM_{name}'] = {'forme': shapes}
        riga = f'{name}: {size[0]:.2f} × {size[1]:.2f} × {size[2]:.2f} m, {m.triangles()} triangoli'
        # Controlli: materiali ammessi, base a terra, misure entro il 10%, muso (i fari) verso +x, LOD entro 80 triangoli.
        if set(mats) - MATERIALI:
            errori.append(f'{name}: materiali fuori elenco {set(mats) - MATERIALI}')
        if abs(lo[2]) > 1e-6:
            errori.append(f'{name}: base a z = {lo[2]:.3f}')
        for k, (v, att) in enumerate(zip(size, attese)):
            if att is not None and abs(v - att) > 0.1 * att:
                errori.append(f'{name}: misura {"lwh"[k]} = {v:.2f} m, attesa {att}')
        if FARI in m.sections and np.concatenate(m.sections[FARI][0])[:, 0].mean() < 0.3 * size[0]:
            errori.append(f'{name}: i fari non sono sul muso (+x)')
        if lod is not None:
            lm = sorted(k for k, s in lod.sections.items() if s[2])
            lod.write_glb(f'{OUT}/{name}_LOD1.glb', f'{name}_LOD1')
            dims[name]['triangoli_lod1'] = lod.triangles()
            riga += f', LOD1 {lod.triangles()}'
            if lod.triangles() > 80 or lm != mats:
                errori.append(f'{name}: LOD1 con {lod.triangles()} triangoli e materiali {lm} (pieno: {mats})')
        elif kind == 'mezzo':
            errori.append(f'{name}: manca il LOD1')
        print(riga + ', ' + ' '.join(mats))
    json.dump(dims, open(f'{OUT}/dimensioni.json', 'w'), indent=1)
    json.dump(coll, open(f'{OUT}/collisioni.json', 'w'), indent=1)
    for e in errori:
        print('ERRORE ' + e)
    return not errori


# ---- Anteprime: una per modello e i fogli alla stessa scala (muso a destra, verso chi guarda).
VISTA = dict(yaw_deg=-35.0, pitch_deg=18.0, light=(0.5, -0.6, 0.7), cull=True)


def sheet(path, names, scale, width=1900):
    """Foglio con i modelli affiancati alla stessa scala (pixel per metro), appoggiati sulla stessa riga di terra."""
    import preview
    from PIL import Image, ImageDraw
    tiles = [(n, np.clip(preview.render(preview.read_glb(f'{OUT}/{n}.glb'), scale=scale, **VISTA) * 255, 0, 255).astype(np.uint8)) for n in names]
    rows, row, w = [], [], 0
    for n, t in tiles:
        tw = max(t.shape[1], 14 + 6 * len(n))              # posto anche per il nome
        if row and w + tw > width:
            rows.append(row)
            row, w = [], 0
        row.append((n, t, tw))
        w += tw
    rows.append(row)
    H = sum(max(t.shape[0] for _, t, _ in r) + 22 for r in rows)
    img = Image.new('RGB', (width, H), (235, 235, 235))
    dr = ImageDraw.Draw(img)
    y = 0
    for r in rows:
        h = max(t.shape[0] for _, t, _ in r)
        x = 0
        for n, t, tw in r:
            img.paste(Image.fromarray(t), (x, y + h - t.shape[0]))
            dr.text((x + 8, y + h + 4), n, fill=(20, 20, 20))
            x += tw
        y += h + 22
    img.save(path)


def previews():
    import preview
    from PIL import Image
    for n in MODELS:
        img = preview.render(preview.read_glb(f'{OUT}/{n}.glb'), W=560, H=420, **VISTA)
        Image.fromarray(np.clip(img * 255, 0, 255).astype(np.uint8)).save(f'{OUT}/anteprima_{n}.png')
    sheet(f'{OUT}/anteprima_mezzi.png', list(MODELS), 52)
    sheet(f'{OUT}/anteprima_mezzi_lod1.png', [f'{n}_LOD1' for n, v in MODELS.items() if v[0] == 'mezzo'], 52)


if __name__ == '__main__':
    ok = build()
    if '--senza-anteprime' not in sys.argv:
        previews()
    sys.exit(0 if ok else 1)
