"""Texture di dettaglio del suolo, procedurali e periodiche (si ripetono senza cuciture), per il materiale del terreno.

Quattro trame di 1024 × 1024 pixel per 4 m di lato (~4 mm per pixel), ciascuna con la luminanza (che modula il colore
dello strato) e la mappa delle normali:
- righe: righe di semina ogni 25 cm con steli e zolle, per i campi (nel materiale seguono l'orientamento del campo);
- erba: ciuffi e macchie a più scale, per prati, sottobosco e zone umide;
- terra: zolle e sassolini, per il suolo nudo, lo sterrato e l'alveo;
- asfalto: grana fine, rappezzi e crepe.

Uso: python3 -I textures.py   → <dati>/texture/<nome>_colore.png e <nome>_normali.png, più anteprima.png"""
import os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from compose import write_png

OUT = '/media/randolph/Data/Melchior-dati/terreno/texture'
N = 1024
TILE_M = 4.0
SEED = 9112


def band_noise(rng, lo, hi, n=N):
    """Rumore periodico limitato alle lunghezze d'onda fra lo e hi metri (filtro nello spettro), normalizzato a ±1."""
    f = np.fft.fftfreq(n, d=TILE_M / n)
    fx, fy = np.meshgrid(f, f)
    fr = np.hypot(fx, fy)
    mask = (fr >= 1.0 / hi) & (fr <= 1.0 / lo)
    spec = np.fft.fft2(rng.standard_normal((n, n))) * mask
    a = np.real(np.fft.ifft2(spec))
    return a / (np.abs(a).max() + 1e-9)


def fbm(rng, scales):
    """Somma di bande di rumore: scales = [(lunghezza d'onda minima, massima, peso), ...]."""
    return sum(w * band_noise(rng, lo, hi) for lo, hi, w in scales)


def worley(rng, count, n=N, warp=0.0):
    """Distanza (in pixel) dal punto caratteristico più vicino, periodica: celle di zolle, sassi, crepe. warp > 0
    deforma le coordinate con un rumore (pixel), così i bordi delle celle non sono dritti."""
    pts = rng.uniform(0, n, (count, 2))
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32)
    if warp > 0:
        xx = (xx + warp * band_noise(rng, 0.05, 0.4).astype(np.float32)) % n
        yy = (yy + warp * band_noise(rng, 0.05, 0.4).astype(np.float32)) % n
    d1 = np.full((n, n), np.inf, np.float32)
    d2 = np.full((n, n), np.inf, np.float32)
    for px, py in pts:
        dx = np.abs(xx - px)
        dy = np.abs(yy - py)
        d = np.hypot(np.minimum(dx, n - dx), np.minimum(dy, n - dy))
        closer = d < d1
        d2 = np.where(closer, d1, np.minimum(d2, d))
        d1 = np.where(closer, d, d1)
    return d1, d2


def normals(height, strength):
    """Mappa delle normali dalla quota (periodica): x verso destra, y verso l'alto, z fuori dal piano."""
    gx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5
    gy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5
    nx, ny, nz = -gx * strength, gy * strength, np.ones_like(height)
    L = np.sqrt(nx * nx + ny * ny + nz * nz)
    return np.stack([nx / L, ny / L, nz / L], axis=-1) * 0.5 + 0.5


def righe(rng):
    y = np.arange(N)[:, None] * TILE_M / N
    rows = 0.5 + 0.5 * np.cos(2 * np.pi * (y / 0.25 + 0.15 * band_noise(rng, 1.0, 4.0)))   # righe ogni 25 cm, un po' ondulate
    stems = band_noise(rng, 0.01, 0.04) * (0.4 + 0.6 * rows)
    clods = fbm(rng, [(0.05, 0.2, 0.6), (0.2, 1.0, 0.4)])
    height = 0.6 * rows + 0.25 * stems + 0.15 * clods
    albedo = 0.5 + 0.35 * (rows - 0.5) + 0.2 * stems + 0.15 * clods
    return albedo, height, 3.0


def erba(rng):
    d1, _ = worley(rng, 220)
    clumps = 1 - np.clip(d1 / 40.0, 0, 1)
    blades = band_noise(rng, 0.008, 0.03)
    patches = fbm(rng, [(0.3, 2.0, 1.0)])
    height = 0.5 * clumps + 0.35 * blades + 0.15 * patches
    albedo = 0.5 + 0.25 * clumps + 0.2 * blades + 0.2 * patches
    return albedo, height, 2.5


def terra(rng):
    d1, d2 = worley(rng, 420, warp=14.0)
    clods = np.sqrt(np.clip((d2 - d1) / 18.0, 0, 1))        # zolle irregolari, fessure morbide
    lumps = fbm(rng, [(0.03, 0.12, 0.6), (0.12, 0.6, 0.4)])  # grumi e avvallamenti
    p1, _ = worley(rng, 700, warp=3.0)
    pebbles = np.clip(1 - p1 / 4.0, 0, 1) * (band_noise(rng, 0.3, 2.0) > -0.2)   # sassolini sparsi a chiazze
    grain = band_noise(rng, 0.008, 0.04)
    height = 0.35 * clods + 0.35 * lumps + 0.15 * pebbles + 0.15 * grain
    albedo = 0.5 + 0.15 * (clods - 0.5) + 0.2 * lumps + 0.2 * pebbles + 0.15 * grain
    return albedo, height, 2.0


def asfalto(rng):
    grain = band_noise(rng, 0.005, 0.02)
    d1, d2 = worley(rng, 25)
    cracks = np.clip(1 - (d2 - d1) / 2.5, 0, 1) * (band_noise(rng, 0.5, 4.0) > 0.2)   # crepe sottili e interrotte
    patches = fbm(rng, [(0.8, 4.0, 1.0)])
    height = 0.6 * grain - 0.8 * cracks + 0.1 * patches
    albedo = 0.5 + 0.2 * grain - 0.35 * cracks + 0.12 * patches
    return albedo, height, 1.5


def main():
    os.makedirs(OUT, exist_ok=True)
    rng = np.random.default_rng(SEED)
    tiles = []
    for name, fn in (('righe', righe), ('erba', erba), ('terra', terra), ('asfalto', asfalto)):
        albedo, height, strength = fn(rng)
        albedo = np.clip(albedo, 0.05, 0.95)
        # Luminanza media a 0,5: nel materiale il colore dello strato si moltiplica per 2 × dettaglio.
        albedo = np.clip(albedo - albedo.mean() + 0.5, 0, 1)
        g = (albedo * 255 + 0.5).astype(np.uint8)
        write_png(f'{OUT}/{name}_colore.png', np.stack([g, g, g], axis=-1))
        nm = (normals(height, strength * N / 64.0) * 255 + 0.5).astype(np.uint8)
        write_png(f'{OUT}/{name}_normali.png', nm)
        tiles.append(np.concatenate([np.stack([g, g, g], axis=-1)[:512, :512], nm[:512, :512]], axis=1))
        print(f'{name}: luminanza {albedo.mean():.2f} ± {albedo.std():.2f}')
    write_png(f'{OUT}/anteprima.png', np.concatenate(tiles, axis=0))


if __name__ == '__main__':
    main()
