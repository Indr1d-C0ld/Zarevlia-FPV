"""Quote a bassa risoluzione per il gioco (schermo del terreno nel modello radio): dalla mappa composta a 10 m a una
griglia di 50 m, con la copertura ridotta a tre classi (nulla, vegetazione, edificato).

Scrive world/data/quote_50m.bin (nel repository, ~1 MB): intestazione di due int32 (lato in celle, passo in m), poi le
quote in decimetri (int16, riga 0 = sud, colonna 0 = ovest), poi la copertura (uint8: 0 nulla, 1 bosco, 2 edificato).

Uso: python3 -I coarse_dem.py"""
import os
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = '/media/randolph/Data/Melchior-dati/terreno/composto'
OUT = os.path.join(HERE, '..', '..', 'world', 'data', 'quote_50m.bin')
K = 5   # 10 m → 50 m


def main():
    h = np.load(f'{DATA}/altezze_10m.npy')[::-1]        # riga 0 = sud
    lc = np.load(f'{DATA}/copertura_10m.npy')[::-1]
    n = h.shape[0] // K
    h = h[:n * K, :n * K].reshape(n, K, n, K)
    # Quota: la media del blocco (il massimo esagererebbe gli spigoli su un terreno ondulato).
    q = np.clip(np.round(h.mean(axis=(1, 3)) * 10), -32768, 32767).astype('<i2')
    lc = lc[:n * K, :n * K].reshape(n, K, n, K)
    wood = (lc == 10).mean(axis=(1, 3)) > 0.5
    built = (lc == 50).mean(axis=(1, 3)) > 0.4
    c = np.where(built, 2, np.where(wood, 1, 0)).astype(np.uint8)
    with open(OUT, 'wb') as f:
        f.write(np.array([n, K * 10], '<i4').tobytes())
        f.write(q.tobytes())
        f.write(c.tobytes())
    print(f'{n} × {n} celle di {K * 10} m; quote {q.min() / 10:.1f}…{q.max() / 10:.1f} m; bosco {wood.mean() * 100:.1f} %, edificato {built.mean() * 100:.2f} %; '
          f'{os.path.getsize(OUT) / 1e6:.2f} MB')


if __name__ == '__main__':
    main()
