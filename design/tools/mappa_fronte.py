"""Disegna la carta del fronte e degli insediamenti di Zarevlia da design/mappa/fronte.json sopra il rilievo e la
copertura del suolo della mappa ricomposta (dati fuori dal repository).

Uso: python3 design/tools/mappa_fronte.py   → design/mappa/fronte.png (richiede Pillow)"""
import json, math, os
import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
MAPPA = os.path.join(HERE, '..', 'mappa')
DATA = '/media/randolph/Data/Melchior-dati/terreno/composto'
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
FONT_B = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
PX_KM = 50          # 20 m per pixel: 1600 × 1600
COL = {'K': (205, 150, 40), 'U': (130, 20, 50), 'F': (130, 130, 130)}


def base():
    """Rilievo ombreggiato e copertura del suolo, con la griglia di 2 km."""
    h = np.load(f'{DATA}/altezze_10m.npy')[::2, ::2]
    lc = np.load(f'{DATA}/copertura_10m.npy')[::2, ::2]
    gy, gx = np.gradient(h, 20.0)
    sl, asp = np.arctan(np.hypot(gx, gy)), np.arctan2(-gx, gy)
    shade = np.clip(np.sin(np.radians(40)) * np.cos(sl) + np.cos(np.radians(40)) * np.sin(sl) * np.cos(np.radians(315) - asp), 0, 1)
    pal = {10: (40, 95, 40), 20: (150, 140, 70), 30: (175, 195, 120), 40: (225, 210, 150), 60: (190, 180, 160), 80: (70, 120, 210),
           90: (80, 160, 170), 95: (0, 120, 90), 100: (200, 220, 170)}
    rgb = np.full(lc.shape + (3,), 200.0)
    for k, v in pal.items():
        rgb[lc == k] = v
    t = (h - h.min()) / (h.max() - h.min())
    rgb = rgb * (0.55 + 0.45 * shade[..., None]) * (0.8 + 0.3 * t[..., None])
    img = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)).convert('RGBA')
    d = ImageDraw.Draw(img)
    f = ImageFont.truetype(FONT, 22)
    n = img.size[0]
    for km in range(0, 33, 2):
        p = km * PX_KM
        d.line([(p, 0), (p, n)], fill=(0, 0, 0), width=1)
        d.line([(0, n - p), (n, n - p)], fill=(0, 0, 0), width=1)
        if km % 4 == 0:
            d.text((p + 3, 3), str(km), fill=(0, 0, 0), font=f)
            d.text((3, n - p - 26), str(km), fill=(0, 0, 0), font=f)
    return img


def main():
    m = json.load(open(os.path.join(MAPPA, 'fronte.json')))
    img = base()
    W = img.size[0]
    P = lambda x, y: (x * PX_KM, (32 - y) * PX_KM)
    ov = Image.new('RGBA', img.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(ov)
    fb, fs = ImageFont.truetype(FONT_B, 22), ImageFont.truetype(FONT, 18)
    loc = [P(*p) for p in m['linea_contatto']]
    d.line(loc, fill=(200, 40, 40, 60), width=int(2 * m['fascia_km'] * PX_KM), joint='curve')
    d.line(loc, fill=(170, 0, 0, 255), width=6, joint='curve')
    for r in m['strade']:
        xy = [P(*p) for p in r['punti']]
        d.line(xy, fill=(255, 245, 220, 230), width=9 if r['principale'] else 6, joint='curve')
        d.line(xy, fill=(150, 80, 20, 255), width=5 if r['principale'] else 3, joint='curve')
    for r in m['ferrovie']:
        xy = [P(*p) for p in r['punti']]
        d.line(xy, fill=(15, 15, 15, 255), width=6, joint='curve')
        for (x0, y0), (x1, y1) in zip(xy[:-1], xy[1:]):
            n = int(math.hypot(x1 - x0, y1 - y0) // 16)
            for i in range(0, n, 2):
                a, b = i / n, min(1, (i + 1) / n)
                d.line([(x0 + (x1 - x0) * a, y0 + (y1 - y0) * a), (x0 + (x1 - x0) * b, y0 + (y1 - y0) * b)], fill=(255, 255, 255, 255), width=2)
    for l in m['localita']:
        cx, cy = P(l['x'], l['y'])
        c = COL[l['parte']] + (255,)
        if l['tipo'] == 'base':
            r = 13
            d.polygon([(cx, cy - r - 4), (cx + r + 2, cy + r), (cx - r - 2, cy + r)], fill=c, outline=(0, 0, 0, 255))
        else:
            r = {'citta': 26, 'nodo': 16, 'villaggio': 11}[l['tipo']]
            d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=c, outline=(0, 0, 0, 255), width=3)
        name = l['nome'] + (f": {l['nota']}" if l.get('nota') and l['tipo'] == 'base' else (f" ({l['nota']})" if l.get('nota') else ''))
        tx, tw = cx + r + 7, d.textlength(name, font=fs)
        if tx + tw > W - 5:
            tx = cx - r - 7 - tw
        d.rectangle([tx - 3, cy - 13, tx + tw + 3, cy + 12], fill=(255, 255, 255, 210))
        d.text((tx, cy - 11), name, fill=(0, 0, 0, 255), font=fs)
    for b in m['ponti']:   # dopo le località: i ponti restano visibili anche sopra un nodo
        cx, cy = P(b['x'], b['y'])
        d.rectangle([cx - 8, cy - 8, cx + 8, cy + 8], fill=(255, 255, 255, 255), outline=(0, 0, 0, 255), width=3)
    for t, x, y in m['etichette']:
        cx, cy = P(x, y)
        tw = d.textlength(t, font=fb)
        d.rectangle([cx - 3, cy - 3, cx + tw + 3, cy + 26], fill=(255, 255, 255, 170))
        d.text((cx, cy), t, fill=(0, 0, 0, 255), font=fb)
    out = Image.new("RGB", (W + 460, W), (255, 255, 255))
    out.paste(Image.alpha_composite(img, ov).convert('RGB'), (0, 0))
    d = ImageDraw.Draw(out)
    lx, ly = W + 20, 30
    d.text((lx, ly), 'Zarevlia: fronte e insediamenti', fill=(0, 0, 0), font=fb)
    d.text((lx, ly + 30), '(approvata, design/07)', fill=(0, 0, 0), font=fs)
    y = ly + 80
    for c, t in ((COL['K'], 'Kestria'), (COL['U'], 'Unione (occupato)'), (COL['F'], 'conteso, nella fascia del fronte')):
        d.ellipse([lx, y, lx + 20, y + 20], fill=c, outline=(0, 0, 0))
        d.text((lx + 30, y), t, fill=(0, 0, 0), font=fs)
        y += 32
    d.polygon([(lx + 10, y - 2), (lx + 22, y + 20), (lx - 2, y + 20)], fill=COL['U'], outline=(0, 0, 0))
    d.text((lx + 30, y), "installazione dell'Unione", fill=(0, 0, 0), font=fs)
    y += 40
    d.rectangle([lx - 2, y, lx + 26, y + 24], fill=(240, 200, 200))
    d.line([lx - 2, y + 12, lx + 26, y + 12], fill=(170, 0, 0), width=6)
    d.text((lx + 36, y + 2), f"linea di contatto e fascia (±{m['fascia_km']} km)", fill=(0, 0, 0), font=fs)
    y += 40
    d.line([lx - 2, y + 10, lx + 26, y + 10], fill=(150, 80, 20), width=5)
    d.text((lx + 36, y), 'strada principale', fill=(0, 0, 0), font=fs)
    y += 34
    d.line([lx - 2, y + 10, lx + 26, y + 10], fill=(15, 15, 15), width=6)
    d.line([lx + 4, y + 10, lx + 12, y + 10], fill=(255, 255, 255), width=2)
    d.text((lx + 36, y), 'ferrovia', fill=(0, 0, 0), font=fs)
    y += 34
    d.rectangle([lx + 4, y + 2, lx + 20, y + 18], fill=(255, 255, 255), outline=(0, 0, 0), width=3)
    d.text((lx + 36, y), 'ponte o diga', fill=(0, 0, 0), font=fs)
    y += 44
    d.text((lx, y), 'griglia di 2 km, coordinate in km', fill=(0, 0, 0), font=fs)
    out.save(os.path.join(MAPPA, 'fronte.png'))
    print('scritto', os.path.join(MAPPA, 'fronte.png'))


if __name__ == '__main__':
    main()
