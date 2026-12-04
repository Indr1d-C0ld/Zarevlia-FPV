"""Carta topografica di Zarevlia per la stazione di terra Orvel GCS (design/05 §4.2): rilievo ombreggiato, curve di
livello ogni 10 m, boschi, acque, strade, ferrovia, ponti ed edifici. I nomi, il reticolo ZRV e tutto ciò che cambia
(fronte, droni, compiti) li disegna il gioco sopra la carta.

Scrive /media/randolph/Data/Melchior-dati/hud/carta_zarevlia.png (4096 × 4096, 7,8 m per pixel, nord in alto), fuori dal
repository: nel gioco entra la texture importata da tools/ue/import_osd_font.py.

Uso: python3 -I tools/hud/carta.py"""
import json, os
import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = '/media/randolph/Data/Melchior-dati/terreno/composto'
OUT = '/media/randolph/Data/Melchior-dati/hud/carta_zarevlia.png'
N = 4096
SIDE = 32004.0
S = 4            # spessore di base delle linee (la carta è a 4096: il doppio della prima versione)
SS = 1           # sovracampionamento del disegno vettoriale


def main():
    h = np.load(f'{DATA}/altezze_10m.npy')          # riga 0 = nord
    lc = np.load(f'{DATA}/copertura_10m.npy')
    # Ricampiona a N × N (media a blocchi dove serve: 3200 → 2048 con indici vicini basta per la carta).
    idx = np.clip((np.arange(N) + 0.5) * h.shape[0] / N, 0, h.shape[0] - 1).astype(int)
    h, lc = h[np.ix_(idx, idx)], lc[np.ix_(idx, idx)]
    step = SIDE / N
    gy, gx = np.gradient(h, step)
    sl, asp = np.arctan(np.hypot(gx, gy) * 3.0), np.arctan2(-gx, gy)      # rilievo esagerato ×3: la steppa è piatta
    shade = np.clip(np.sin(np.radians(45)) * np.cos(sl) + np.cos(np.radians(45)) * np.sin(sl) * np.cos(np.radians(315) - asp), 0, 1)
    # Carta chiara: fondo avorio, boschi verdi, prati verde pallido, coltivi avorio, acqua azzurra, palude azzurro-verde.
    pal = {10: (176, 205, 160), 20: (214, 220, 180), 30: (222, 228, 196), 40: (240, 234, 212), 60: (226, 216, 198), 80: (150, 196, 232),
           90: (178, 214, 214)}
    rgb = np.full((N, N, 3), 240.0)
    for k, v in pal.items():
        rgb[lc == k] = v
    rgb *= (0.72 + 0.4 * shade)[..., None]
    # Curve di livello ogni 10 m (più scure ogni 50): dove la quota cambia classe fra pixel vicini.
    for interval, dark in ((10.0, 0.86), (50.0, 0.68)):
        q = np.floor(h / interval)
        edge = np.zeros_like(q, bool)
        edge[:-1] |= q[:-1] != q[1:]
        edge[:, :-1] |= q[:, :-1] != q[:, 1:]
        edge &= lc != 80
        rgb[edge] = rgb[edge] * dark + np.array([150, 110, 70]) * (1 - dark)
    base = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)).resize((N * SS, N * SS), Image.BILINEAR)
    d = ImageDraw.Draw(base)
    k = N * SS / SIDE

    def P(x, y):
        return (x * k, (SIDE - y) * k)

    roads = json.load(open(f'{DATA}/strade.json'))
    ab = json.load(open(f'{DATA}/abitati.json'))
    # Vie degli abitati, poi strade secondarie, principali, ferrovia.
    for v in ab.get('vie', []):
        pts = v['punti'] if isinstance(v, dict) else v
        d.line([P(*p) for p in pts], fill=(150, 140, 125), width=S)
    order = {'secondaria': 0, 'principale': 1, 'ferrovia': 2}
    for r in sorted(roads['tracciati'], key=lambda r: order.get(r['tipo'], 0)):
        pts = [P(*p) for p in r['punti']]
        if r['tipo'] == 'principale':
            d.line(pts, fill=(120, 60, 40), width=3 * S + 1)
            d.line(pts, fill=(232, 150, 90), width=2 * S - 1)
        elif r['tipo'] == 'ferrovia':
            d.line(pts, fill=(30, 30, 30), width=S + 1)
            # Trattini bianchi: il segno convenzionale della ferrovia.
            acc = 0.0
            for a, b in zip(r['punti'][:-1], r['punti'][1:]):
                seg = float(np.hypot(b[0] - a[0], b[1] - a[1]))
                if int(acc / 300) % 2 == 0:
                    d.line([P(*a), P(*b)], fill=(245, 245, 245), width=max(1, S - 1))
                acc += seg
        else:
            d.line(pts, fill=(110, 95, 80), width=S)
    # Ponti: segno a staffa; distrutti in rosso.
    for b in roads['ponti']:
        col = (200, 30, 30) if b['stato'] == 'distrutto' else (20, 20, 20)
        d.line([P(*b['da']), P(*b['a'])], fill=col, width=3 * S)
    # Edifici: rettangoli scuri orientati (i crollati più chiari).
    for e in ab['edifici']:
        c, s = np.cos(e['yaw']), np.sin(e['yaw'])
        L, W = max(e['l'], 14.0) / 2, max(e['w'], 12.0) / 2      # ingranditi al minimo leggibile
        pts = [P(e['x'] + dx * c - dy * s, e['y'] + dx * s + dy * c) for dx, dy in ((-L, -W), (L, -W), (L, W), (-L, W))]
        d.polygon(pts, fill=(150, 140, 135) if e['stato'] == 'crollato' else (70, 62, 60))
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    base.resize((N, N), Image.LANCZOS).save(OUT)
    print(f'{OUT}: {os.path.getsize(OUT) / 1e6:.1f} MB')


if __name__ == '__main__':
    main()
