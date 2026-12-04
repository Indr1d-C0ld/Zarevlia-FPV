"""Anteprima dei modelli .glb senza motore: rasterizzazione con z-buffer e luce diffusa, vista di tre quarti.

Uso: python3 -I preview.py <uscita.png> <file.glb> [...]   (in fila, ciascuno nel suo riquadro)"""
import json, struct, sys, os
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'terrain'))
from compose import write_png

COLORS = {'Corteccia': (0.35, 0.24, 0.16), 'Aghi': (0.13, 0.30, 0.12), 'Foglie': (0.20, 0.38, 0.12), 'Foglie_chiare': (0.32, 0.45, 0.16), 'Corteccia_betulla': (0.85, 0.83, 0.78), 'Foglie_salice': (0.42, 0.5, 0.33),
          'Muro_casa': (0.85, 0.78, 0.6), 'Tetto_casa': (0.45, 0.47, 0.5), 'Cemento': (0.62, 0.6, 0.57), 'Infisso': (0.9, 0.9, 0.88),
          'Vetro': (0.12, 0.14, 0.17), 'Legno': (0.42, 0.28, 0.16), 'Mattone': (0.6, 0.3, 0.2), 'Macerie': (0.48, 0.45, 0.42),
          'Pannelli': (0.75, 0.74, 0.7), 'Lamiera': (0.55, 0.58, 0.55), 'Lamiera_ruggine': (0.55, 0.3, 0.15),
          'Intonaco_chiesa': (0.95, 0.94, 0.9), 'Tetto_chiesa': (0.25, 0.45, 0.35), 'Oro': (0.85, 0.65, 0.25),
          # Mezzi, apparati e persone (vehicles.py): colori di sola anteprima.
          'Carrozzeria': (0.47, 0.55, 0.42), 'Telone': (0.36, 0.38, 0.27), 'Gomma': (0.09, 0.09, 0.09), 'Metallo_scuro': (0.24, 0.25, 0.27),
          'Metallo_chiaro': (0.72, 0.73, 0.75), 'Fari': (1.0, 0.93, 0.6), 'Sigla': (0.12, 0.3, 0.75), 'Mimetico': (0.3, 0.36, 0.2),
          'Pelle': (0.85, 0.65, 0.5), 'Abito_sopra': (0.25, 0.36, 0.58), 'Abito_sotto': (0.2, 0.2, 0.26), 'Scarpe': (0.1, 0.08, 0.07)}


def read_glb(path):
    d = open(path, 'rb').read()
    jl = struct.unpack('<I', d[12:16])[0]
    js = json.loads(d[20:20 + jl])
    b = d[20 + jl + 8:]
    def acc(i):
        a = js['accessors'][i]
        v = js['bufferViews'][a['bufferView']]
        n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3}[a['type']]
        dt = np.uint32 if a['componentType'] == 5125 else np.float32
        return np.frombuffer(b[v['byteOffset']:v['byteOffset'] + v['byteLength']], dt).reshape(-1, n) if n > 1 else \
            np.frombuffer(b[v['byteOffset']:v['byteOffset'] + v['byteLength']], dt)
    out = []
    for p in js['meshes'][0]['primitives']:
        V = acc(p['attributes']['POSITION'])
        V = np.column_stack([V[:, 0], -V[:, 2], V[:, 1]])          # di nuovo z verso l'alto
        out.append((js['materials'][p['material']]['name'], V, acc(p['indices']).reshape(-1, 3)))
    return out


def render(parts, W=360, H=480, yaw_deg=35.0, pitch_deg=12.0, scale=None, light=(-0.4, -0.6, 0.7), cull=False):
    """Con scale (pixel per metro) il riquadro prende la misura del modello: serve ai fogli alla stessa scala. Con cull
    le facce girate dall'altra parte non si disegnano, come in Unreal: un verso sbagliato si vede come un buco."""
    allv = np.concatenate([v for _, v, _ in parts])
    lo, hi = allv.min(0), allv.max(0)
    yaw, pitch = np.radians(yaw_deg), np.radians(pitch_deg)
    Rz = np.array([[np.cos(yaw), -np.sin(yaw), 0], [np.sin(yaw), np.cos(yaw), 0], [0, 0, 1]])
    Rx = np.array([[1, 0, 0], [0, np.cos(pitch), -np.sin(pitch)], [0, np.sin(pitch), np.cos(pitch)]])
    light = np.array(light) / np.linalg.norm(light)
    span = max(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2])
    s = 0.85 * min(W, H) / span
    cx = cz = 0.0
    if scale is not None:
        Pa = (allv - (lo + hi) / 2) @ (Rx @ Rz).T
        s = float(scale)
        W, H = int(np.ceil(np.ptp(Pa[:, 0]) * s)) + 16, int(np.ceil(np.ptp(Pa[:, 2]) * s)) + 16
        cx, cz = (Pa[:, 0].max() + Pa[:, 0].min()) / 2, (Pa[:, 2].max() + Pa[:, 2].min()) / 2
    img = np.full((H, W, 3), 0.92)
    zb = np.full((H, W), np.inf)
    for mat, V, I in parts:
        P = (V - (lo + hi) / 2) @ (Rx @ Rz).T
        col = np.array(COLORS.get(mat, (0.6, 0.6, 0.6)))
        for a, b, c in I:
            n = np.cross(V[b] - V[a], V[c] - V[a])
            n /= max(np.linalg.norm(n), 1e-12)
            if cull and ((Rx @ Rz) @ n)[1] > 0:
                continue
            shade = 0.35 + 0.65 * max(0.0, float(n @ light))
            tri = P[[a, b, c]]
            xs = W / 2 + (tri[:, 0] - cx) * s
            ys = H / 2 - (tri[:, 2] - cz) * s
            ds = tri[:, 1]
            x0, x1 = int(max(0, np.floor(xs.min()))), int(min(W - 1, np.ceil(xs.max())))
            y0, y1 = int(max(0, np.floor(ys.min()))), int(min(H - 1, np.ceil(ys.max())))
            if x0 > x1 or y0 > y1:
                continue
            yy, xx = np.mgrid[y0:y1 + 1, x0:x1 + 1]
            den = (ys[1] - ys[2]) * (xs[0] - xs[2]) + (xs[2] - xs[1]) * (ys[0] - ys[2])
            if abs(den) < 1e-9:
                continue
            w0 = ((ys[1] - ys[2]) * (xx - xs[2]) + (xs[2] - xs[1]) * (yy - ys[2])) / den
            w1 = ((ys[2] - ys[0]) * (xx - xs[2]) + (xs[0] - xs[2]) * (yy - ys[2])) / den
            w2 = 1 - w0 - w1
            inside = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
            z = w0 * ds[0] + w1 * ds[1] + w2 * ds[2]
            sub = zb[y0:y1 + 1, x0:x1 + 1]
            m = inside & (z < sub)
            sub[m] = z[m]
            img[y0:y1 + 1, x0:x1 + 1][m] = col * shade
    return img


def main():
    tiles = [render(read_glb(p)) for p in sys.argv[2:]]
    write_png(sys.argv[1], np.clip(np.concatenate(tiles, axis=1) * 255, 0, 255))


if __name__ == '__main__':
    main()
