"""Font Melchior dell'OSD (design/05 §3 e §6): caratteri 12×18 bianchi bordati di nero, come negli OSD analogici veri.
Tutto disegnato da questo script, senza font di terzi: le lettere su una matrice 5×7 di punti da 2 pixel, le sigle
delle unità con una matrice 3×5, i simboli (batteria, casa, frecce, orizzonte, barre) con primitive.

L'ordine dei glifi è quello del nucleo hud/ (mel::osd::Glyph): prima i 95 caratteri ASCII 0x20–0x7E, poi i glifi
speciali da Glyph::First. Scrive design/hud/font_melchior.png (atlante di 16 colonne, celle ingrandite ×4) e
design/hud/font_melchior_anteprima.png.

Uso: python3 -I tools/hud/font.py"""
import math, os
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, '..', '..', 'design', 'hud')
CW, CH, COLS, SCALE = 12, 18, 16, 4

# Matrice 5×7, una riga per valore (bit 4 = colonna di sinistra), da 0x20 a 0x7E.
F57 = [
    (0, 0, 0, 0, 0, 0, 0), (4, 4, 4, 4, 4, 0, 4), (10, 10, 10, 0, 0, 0, 0), (10, 10, 31, 10, 31, 10, 10), (4, 15, 20, 14, 5, 30, 4),
    (24, 25, 2, 4, 8, 19, 3), (12, 18, 20, 8, 21, 18, 13), (12, 4, 8, 0, 0, 0, 0), (2, 4, 8, 8, 8, 4, 2), (8, 4, 2, 2, 2, 4, 8),
    (0, 4, 21, 14, 21, 4, 0), (0, 4, 4, 31, 4, 4, 0), (0, 0, 0, 0, 12, 4, 8), (0, 0, 0, 31, 0, 0, 0), (0, 0, 0, 0, 0, 12, 12),
    (0, 1, 2, 4, 8, 16, 0),
    (14, 17, 19, 21, 25, 17, 14), (4, 12, 4, 4, 4, 4, 14), (14, 17, 1, 2, 4, 8, 31), (31, 2, 4, 2, 1, 17, 14), (2, 6, 10, 18, 31, 2, 2),
    (31, 16, 30, 1, 1, 17, 14), (6, 8, 16, 30, 17, 17, 14), (31, 1, 2, 4, 8, 8, 8), (14, 17, 17, 14, 17, 17, 14), (14, 17, 17, 15, 1, 2, 12),
    (0, 12, 12, 0, 12, 12, 0), (0, 12, 12, 0, 12, 4, 8), (2, 4, 8, 16, 8, 4, 2), (0, 0, 31, 0, 31, 0, 0), (8, 4, 2, 1, 2, 4, 8),
    (14, 17, 1, 2, 4, 0, 4), (14, 17, 1, 13, 21, 21, 14),
    (14, 17, 17, 17, 31, 17, 17), (30, 17, 17, 30, 17, 17, 30), (14, 17, 16, 16, 16, 17, 14), (28, 18, 17, 17, 17, 18, 28),
    (31, 16, 16, 30, 16, 16, 31), (31, 16, 16, 30, 16, 16, 16), (14, 17, 16, 23, 17, 17, 15), (17, 17, 17, 31, 17, 17, 17),
    (14, 4, 4, 4, 4, 4, 14), (7, 2, 2, 2, 2, 18, 12), (17, 18, 20, 24, 20, 18, 17), (16, 16, 16, 16, 16, 16, 31),
    (17, 27, 21, 21, 17, 17, 17), (17, 17, 25, 21, 19, 17, 17), (14, 17, 17, 17, 17, 17, 14), (30, 17, 17, 30, 16, 16, 16),
    (14, 17, 17, 17, 21, 18, 13), (30, 17, 17, 30, 20, 18, 17), (15, 16, 16, 14, 1, 1, 30), (31, 4, 4, 4, 4, 4, 4),
    (17, 17, 17, 17, 17, 17, 14), (17, 17, 17, 17, 17, 10, 4), (17, 17, 17, 21, 21, 21, 10), (17, 17, 10, 4, 10, 17, 17),
    (17, 17, 17, 10, 4, 4, 4), (31, 1, 2, 4, 8, 16, 31),
    (14, 8, 8, 8, 8, 8, 14), (0, 16, 8, 4, 2, 1, 0), (14, 2, 2, 2, 2, 2, 14), (4, 10, 17, 0, 0, 0, 0), (0, 0, 0, 0, 0, 0, 31),
    (8, 4, 2, 0, 0, 0, 0),
    (0, 0, 14, 1, 15, 17, 15), (16, 16, 22, 25, 17, 17, 30), (0, 0, 14, 16, 16, 17, 14), (1, 1, 13, 19, 17, 17, 15),
    (0, 0, 14, 17, 31, 16, 14), (6, 9, 8, 28, 8, 8, 8), (0, 15, 17, 17, 15, 1, 14), (16, 16, 22, 25, 17, 17, 17),
    (4, 0, 12, 4, 4, 4, 14), (2, 0, 6, 2, 2, 18, 12), (16, 16, 18, 20, 24, 20, 18), (12, 4, 4, 4, 4, 4, 14),
    (0, 0, 26, 21, 21, 17, 17), (0, 0, 22, 25, 17, 17, 17), (0, 0, 14, 17, 17, 17, 14), (0, 0, 30, 17, 30, 16, 16),
    (0, 0, 13, 19, 15, 1, 1), (0, 0, 22, 25, 16, 16, 16), (0, 0, 14, 16, 14, 1, 30), (8, 8, 28, 8, 8, 9, 6),
    (0, 0, 17, 17, 17, 19, 13), (0, 0, 17, 17, 17, 10, 4), (0, 0, 17, 17, 21, 21, 10), (0, 0, 17, 10, 4, 10, 17),
    (0, 0, 17, 17, 15, 1, 14), (0, 0, 31, 2, 4, 8, 31),
    (2, 4, 4, 8, 4, 4, 2), (4, 4, 4, 4, 4, 4, 4), (8, 4, 4, 2, 4, 4, 8), (0, 0, 8, 21, 2, 0, 0),
]
assert len(F57) == 95

# Matrice 3×5 per le sigle delle unità.
F35 = {
    'A': '010101111101101', 'B': '110101110101110', 'C': '011100100100011', 'd': '001001011101011', 'h': '100100110101101',
    'k': '100101110101101', 'm': '000000111111101', 'S': '011100010001110', 's': '000011110011110', 'L': '100100100100111',
    'Q': '010101101111011', 'N': '111101101101101', 'R': '110101110101101', 'V': '101101101101010', 'T': '111010010010010',
    'X': '101101010101101', 'M': '101111111101101', 'O': '111101101101111', 'H': '101101111101101', 'W': '101101111111101',
    '/': '001001010100100', ' ': '000000000000000',
}

SPECIAL = ['BATT', 'VOLT', 'AMP', 'MAH', 'WATT', 'MAHKM', 'CELSIUS', 'CLOCK', 'FLYTIME', 'THR', 'ALT', 'VARIO', 'KMH', 'MS', 'M', 'KM',
           'DEG', 'HEADING', 'SAT', 'RSSI', 'DBM', 'LQ', 'PCT', 'SNR', 'DB', 'VTX', 'MW', 'FIBER', 'MOTOR', 'HOME']
SPECIAL += [f'ARROW{i}' for i in range(16)] + [f'AH{i}' for i in range(9)]
SPECIAL += ['AHCENTER', 'SIDEBAR0', 'SIDEBAR1', 'SIDEBAR2', 'CROSSL', 'CROSSC', 'CROSSR', 'CAMTILT']
SPECIAL += [f'BAR{i}' for i in range(5)] + ['HEADINGTICK', 'HEADINGMAJOR', 'HEADINGN', 'HEADINGE', 'HEADINGS', 'HEADINGW']
assert len(SPECIAL) == 74


def blank():
    return Image.new('1', (CW, CH), 0)


def epx(src):
    """Raddoppio che arrotonda le scalette (regola EPX/Scale2x): le diagonali restano di spessore costante."""
    w, h = src.size
    p = src.load()
    out = Image.new('1', (w * 2, h * 2), 0)
    o = out.load()
    def g(x, y):
        return 1 if 0 <= x < w and 0 <= y < h and p[x, y] else 0
    for y in range(h):
        for x in range(w):
            P, A, B, C, D = g(x, y), g(x, y - 1), g(x + 1, y), g(x - 1, y), g(x, y + 1)
            o[2 * x, 2 * y] = A if (C == A and C != D and A != B) else P
            o[2 * x + 1, 2 * y] = B if (A == B and A != C and B != D) else P
            o[2 * x, 2 * y + 1] = C if (D == C and D != B and C != A) else P
            o[2 * x + 1, 2 * y + 1] = D if (B == D and B != A and D != C) else P
    return out


def big(ch, im=None, ox=1, oy=2):
    """Carattere dalla matrice 5×7, raddoppiato a 10×14 con le diagonali rifinite al pixel."""
    im = im or blank()
    rows = F57[ord(ch) - 32]
    m = Image.new('1', (5, 7), 0)
    mp = m.load()
    for r, bits in enumerate(rows):
        for c in range(5):
            if bits & (16 >> c):
                mp[c, r] = 1
    e = epx(m).load()
    px = im.load()
    for yy in range(14):
        for xx in range(10):
            x, y = ox + xx, oy + yy
            if e[xx, yy] and 0 <= x < CW and 0 <= y < CH:
                px[x, y] = 1
    return im


def small(text, im=None, ox=0, oy=6):
    """Sigla con la matrice 3×5 (4 pixel per lettera)."""
    im = im or blank()
    px = im.load()
    for i, ch in enumerate(text):
        bits = F35[ch]
        for r in range(5):
            for c in range(3):
                if bits[r * 3 + c] == '1':
                    x, y = ox + i * 4 + c, oy + r
                    if 0 <= x < CW and 0 <= y < CH:
                        px[x, y] = 1
    return im


def two_lines(a, b):
    im = small(a, oy=3, ox=(CW - len(a) * 4 + 1) // 2)
    return small(b, im, oy=10, ox=(CW - len(b) * 4 + 1) // 2)


def arrow(k):
    """Freccia in 16 direzioni, in senso orario a partire da "avanti" (in alto)."""
    s = 8
    im = Image.new('L', (CW * s, CH * s), 0)
    d = ImageDraw.Draw(im)
    a = math.radians(k * 22.5)
    cx, cy = CW * s / 2, CH * s / 2
    def rot(x, y):
        return (cx + x * math.cos(a) - y * math.sin(a), cy + x * math.sin(a) + y * math.cos(a))
    L = 7.0 * s
    d.polygon([rot(0, -L), rot(4.2 * s, -L + 5.5 * s), rot(1.2 * s, -L + 5.5 * s), rot(1.2 * s, L * 0.8), rot(-1.2 * s, L * 0.8),
               rot(-1.2 * s, -L + 5.5 * s), rot(-4.2 * s, -L + 5.5 * s)], fill=255)
    return im.resize((CW, CH), Image.BOX).point(lambda v: 255 if v > 110 else 0).convert('1')


def special(name):
    im = blank()
    d = ImageDraw.Draw(im)
    if name == 'BATT':
        d.rectangle([2, 4, 9, 15], outline=1); d.rectangle([4, 2, 7, 3], fill=1); d.rectangle([4, 9, 7, 13], fill=1)
    elif name == 'VOLT': im = big('V')
    elif name == 'AMP': im = big('A')
    elif name == 'WATT': im = big('W')
    elif name == 'M': im = big('m')
    elif name == 'PCT': im = big('%')
    elif name == 'MAH': im = small('mAh')
    elif name == 'MAHKM': im = two_lines('mAh', '/km')
    elif name == 'KMH': im = two_lines('km', '/h')
    elif name == 'MS': im = small('m/s')
    elif name == 'KM': im = small('km', ox=2)
    elif name == 'DBM': im = small('dBm')
    elif name == 'DB': im = small('dB', ox=2)
    elif name == 'MW': im = small('mW', ox=2)
    elif name == 'LQ': im = small('LQ', ox=2)
    elif name == 'SNR': im = small('SNR')
    elif name == 'VTX': im = small('VTX')
    elif name == 'THR': im = small('THR')
    elif name == 'MOTOR': im = small('MOT')
    elif name == 'DEG': d.ellipse([1, 2, 5, 6], outline=1)
    elif name == 'CELSIUS':
        d.ellipse([0, 2, 3, 5], outline=1); im = big('C', im, ox=3, oy=3)
    elif name == 'CLOCK':
        d.ellipse([1, 4, 10, 13], outline=1); d.line([5, 6, 5, 9], fill=1); d.line([5, 9, 8, 9], fill=1)
    elif name == 'FLYTIME':
        d.ellipse([1, 5, 10, 14], outline=1); d.line([5, 7, 5, 10], fill=1); d.line([5, 10, 7, 8], fill=1)
        d.rectangle([4, 2, 7, 3], fill=1)
    elif name == 'ALT':
        d.polygon([(5, 2), (1, 7), (10, 7)], fill=1); d.rectangle([5, 7, 6, 12], fill=1); d.rectangle([1, 14, 10, 15], fill=1)
    elif name == 'VARIO':
        d.polygon([(3, 2), (0, 6), (6, 6)], fill=1); d.rectangle([3, 6, 3, 13], fill=1)
        d.polygon([(8, 15), (5, 11), (11, 11)], fill=1); d.rectangle([8, 4, 8, 11], fill=1)
    elif name == 'HEADING':
        d.polygon([(5, 2), (1, 12), (5, 9), (6, 9), (10, 12), (6, 2)], fill=1); d.rectangle([5, 14, 6, 15], fill=1)
    elif name == 'SAT':
        d.rectangle([4, 6, 7, 11], fill=1); d.rectangle([0, 7, 2, 10], outline=1); d.rectangle([9, 7, 11, 10], outline=1)
        d.line([5, 12, 5, 14], fill=1); d.line([3, 15, 8, 15], fill=1)
    elif name == 'RSSI':
        for i, h in enumerate((3, 6, 9, 12)):
            d.rectangle([i * 3, 15 - h, i * 3 + 1, 15], fill=1)
    elif name == 'FIBER':
        d.ellipse([1, 3, 10, 12], outline=1); d.ellipse([4, 6, 7, 9], outline=1); d.line([10, 8, 10, 15], fill=1); d.line([10, 15, 11, 15], fill=1)
    elif name == 'HOME':
        d.polygon([(5, 2), (0, 8), (11, 8), (6, 2)], fill=1); d.rectangle([2, 8, 9, 15], outline=1); d.rectangle([5, 11, 6, 15], fill=1)
    elif name.startswith('ARROW'): im = arrow(int(name[5:]))
    elif name.startswith('AH') and name[2:].isdigit():
        y = int(name[2:]) * 2
        d.rectangle([0, y, CW - 1, y + 1], fill=1)
    elif name == 'AHCENTER':
        d.ellipse([3, 6, 8, 11], outline=1); d.rectangle([0, 8, 2, 9], fill=1); d.rectangle([9, 8, 11, 9], fill=1)
    elif name.startswith('SIDEBAR'):
        # Asta continua da cella a cella con una tacca per cella, in tre posizioni: le tacche scorrono, l'asta no.
        y = 2 + 6 * int(name[7:])
        d.rectangle([5, 0, 6, CH - 1], fill=1); d.rectangle([2, y, 9, y + 1], fill=1)
    elif name == 'CROSSL': d.rectangle([2, 8, 11, 9], fill=1)
    elif name == 'CROSSR': d.rectangle([0, 8, 9, 9], fill=1)
    elif name == 'CROSSC':
        d.rectangle([0, 8, 11, 9], fill=1); d.rectangle([5, 3, 6, 14], fill=1)
    elif name == 'CAMTILT':
        d.rectangle([1, 6, 8, 12], outline=1); d.polygon([(8, 8), (11, 6), (11, 12), (8, 10)], fill=1)
    elif name.startswith('BAR'):
        n = int(name[3:])
        d.rectangle([0, 5, 11, 12], outline=1)
        if n:
            d.rectangle([1, 6, min(10, n * 3 - (1 if n < 4 else -1)), 11], fill=1)
    elif name == 'HEADINGTICK': d.rectangle([5, 12, 6, 16], fill=1)
    elif name == 'HEADINGMAJOR': d.rectangle([5, 6, 6, 16], fill=1)
    elif name.startswith('HEADING') and len(name) == 8:
        im = big(name[7], oy=0); ImageDraw.Draw(im).rectangle([5, 15, 6, 17], fill=1)
    else:
        raise ValueError(name)
    return im


def outlined_hd(mask, smooth=True):
    """Glifo per l'OSD in alta definizione: 48×72, contorni arrotondati, bordo nero di 3 pixel. I glifi che si
    accostano da cella a cella (orizzonte, barre, mirino) restano squadrati, altrimenti le giunzioni si vedrebbero."""
    m = epx(epx(mask)) if smooth else mask.resize((mask.width * 4, mask.height * 4), Image.NEAREST)
    w, h = m.size
    p = m.load()
    edge = m.filter(ImageFilter.MaxFilter(7)).load()
    out = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    o = out.load()
    for y in range(h):
        for x in range(w):
            if p[x, y]: o[x, y] = (255, 255, 255, 255)
            elif edge[x, y]: o[x, y] = (0, 0, 0, 255)
    return out


def outlined(mask):
    """Bianco pieno con bordo nero di un pixel (anche in diagonale), su fondo trasparente."""
    w = mask.load()
    out = Image.new('RGBA', (CW, CH), (0, 0, 0, 0))
    o = out.load()
    for y in range(CH):
        for x in range(CW):
            if w[x, y]:
                o[x, y] = (255, 255, 255, 255)
            elif any(0 <= x + dx < CW and 0 <= y + dy < CH and w[x + dx, y + dy] for dx in (-1, 0, 1) for dy in (-1, 0, 1)):
                o[x, y] = (0, 0, 0, 255)
    return out


def main():
    glyphs = [big(chr(32 + i)) for i in range(95)] + [special(n) for n in SPECIAL]
    rows = (len(glyphs) + COLS - 1) // COLS
    atlas = Image.new('RGBA', (COLS * CW, rows * CH), (0, 0, 0, 0))
    for i, g in enumerate(glyphs):
        atlas.paste(outlined(g), ((i % COLS) * CW, (i // COLS) * CH))
    big_atlas = atlas.resize((atlas.width * SCALE, atlas.height * SCALE), Image.NEAREST)
    big_atlas.save(os.path.join(OUT, 'font_melchior.png'))
    hd = Image.new('RGBA', big_atlas.size, (0, 0, 0, 0))
    joined = ('AH', 'SIDEBAR', 'CROSS', 'BAR', 'HEADINGTICK', 'HEADINGMAJOR')
    for i, g in enumerate(glyphs):
        smooth = i < 95 or not SPECIAL[i - 95].startswith(joined)
        hd.paste(outlined_hd(g, smooth), ((i % COLS) * CW * SCALE, (i // COLS) * CH * SCALE))
    hd.save(os.path.join(OUT, 'font_melchior_hd.png'))
    prev_hd = Image.new('RGBA', hd.size, (70, 110, 80, 255))
    prev_hd.alpha_composite(hd)
    prev_hd.convert('RGB').save(os.path.join(OUT, 'font_melchior_hd_anteprima.png'))
    prev = Image.new('RGBA', big_atlas.size, (70, 110, 80, 255))
    prev.alpha_composite(big_atlas)
    prev.convert('RGB').save(os.path.join(OUT, 'font_melchior_anteprima.png'))
    print(f'{len(glyphs)} glifi ({95} ASCII + {len(SPECIAL)} speciali), atlante {COLS} × {rows} celle di {CW * SCALE} × {CH * SCALE} px')


if __name__ == '__main__':
    main()
