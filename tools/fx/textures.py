"""Texture degli effetti (design/13): uno sbuffo sfumato e irregolare, generato qui, senza immagini di terzi.
Le particelle del gioco sono quadrati rivolti alla telecamera con questa texture: fumo, fuoco, polvere, lampo.

Scrive <dati>/effetti/T_Sbuffo.png e T_Anello.png (256 × 256, grigi: il valore è l'opacità).

Uso: python3 -I textures.py"""
import os
import numpy as np
from PIL import Image

OUT = '/media/randolph/Data/Melchior-dati/effetti'


def noise(n, cells, rng):
    """Rumore a valori su una griglia di celle, interpolato in modo morbido."""
    g = rng.random((cells + 1, cells + 1))
    t = np.linspace(0, cells, n, endpoint=False)
    i = t.astype(int)
    f = t - i
    f = f * f * (3 - 2 * f)
    a = g[i][:, i] * (1 - f)[None, :] + g[i][:, i + 1] * f[None, :]
    b = g[i + 1][:, i] * (1 - f)[None, :] + g[i + 1][:, i + 1] * f[None, :]
    return a * (1 - f)[:, None] + b * f[:, None]


def puff(n=256, seed=7):
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:n, 0:n]
    u, v = (x + 0.5) / n * 2 - 1, (y + 0.5) / n * 2 - 1
    fbm = sum(noise(n, c, rng) * w for c, w in ((3, 0.5), (6, 0.27), (12, 0.15), (24, 0.08)))
    # Il bordo dello sbuffo è spostato dal rumore: contorno a lobi, non un cerchio.
    r = np.sqrt(u * u + v * v) + (fbm - 0.5) * 0.55
    a = np.clip(1.0 - r / 0.82, 0, 1)
    a = a * a * (3 - 2 * a)
    a *= 0.65 + 0.35 * fbm / fbm.max()
    edge = np.clip((1 - np.maximum(np.abs(u), np.abs(v))) / 0.06, 0, 1)   # mai tagliato dal bordo del quadrato
    return np.clip(a * edge, 0, 1)


def ring(n=256, seed=11):
    """Anello dell'onda d'urto a terra: una corona sottile e irregolare, più densa sul bordo esterno."""
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:n, 0:n]
    u, v = (x + 0.5) / n * 2 - 1, (y + 0.5) / n * 2 - 1
    r = np.sqrt(u * u + v * v)
    fbm = sum(noise(n, c, rng) * w for c, w in ((4, 0.5), (9, 0.3), (20, 0.2)))
    edge = 0.86 + (fbm - 0.5) * 0.10
    a = np.clip((r - (edge - 0.34)) / 0.34, 0, 1) ** 2.2 * np.clip((edge - r) / 0.05, 0, 1)
    return np.clip(a * (0.7 + 0.3 * fbm / fbm.max()), 0, 1)


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    b = ring()
    Image.fromarray((b * 255).astype(np.uint8), 'L').save(f'{OUT}/T_Anello.png')
    print(f'T_Anello.png: opacità media {b.mean():.2f}, massima {b.max():.2f}, al centro {b[128, 128]:.2f}, sul bordo {max(b[0].max(), b[:, 0].max()):.2f}')
    a = puff()
    Image.fromarray((a * 255).astype(np.uint8), 'L').save(f'{OUT}/T_Sbuffo.png')
    print(f'T_Sbuffo.png: opacità media {a.mean():.2f}, massima {a.max():.2f}, sul bordo {max(a[0].max(), a[-1].max(), a[:, 0].max(), a[:, -1].max()):.2f}')
