"""Lettore minimo di GeoTIFF a riquadri (solo numpy): deflate, predittore orizzontale o in virgola mobile.
Basta per Copernicus DEM GLO-30 e ESA WorldCover; legge la prima immagine (risoluzione piena) e una finestra."""
import struct, zlib
import numpy as np

_TYPES = {1: ('B', 1), 2: ('s', 1), 3: ('H', 2), 4: ('I', 4), 12: ('d', 8), 16: ('Q', 8)}


class GeoTiff:
    def __init__(self, path):
        self.f = open(path, 'rb')
        head = self.f.read(8)
        if head[:2] != b'II' or struct.unpack_from('<H', head, 2)[0] != 42:
            raise ValueError('solo TIFF little-endian classici')
        off = struct.unpack_from('<I', head, 4)[0]
        self.tags = self._ifd(off)
        t = self.tags
        self.width, self.height = t[256][0], t[257][0]
        self.bits, self.compression = t[258][0], t[259][0]
        self.predictor = t.get(317, [1])[0]
        self.sampleformat = t.get(339, [1])[0]
        self.tw, self.th = t[322][0], t[323][0]
        self.offsets, self.counts = t[324], t[325]
        sx, sy, _ = t[33550]
        _, _, _, x0, y0, _ = t[33922]
        self.lon0, self.lat0, self.dlon, self.dlat = x0, y0, sx, sy  # angolo nord-ovest, passo in gradi
        if self.compression not in (1, 8, 32946):
            raise ValueError(f'compressione {self.compression} non gestita')
        self.dtype = np.dtype('<f4') if self.sampleformat == 3 else np.dtype(f'<u{self.bits // 8}')

    def _ifd(self, off):
        self.f.seek(off)
        n = struct.unpack('<H', self.f.read(2))[0]
        raw = self.f.read(12 * n)
        tags = {}
        for i in range(n):
            tag, typ, cnt = struct.unpack_from('<HHI', raw, 12 * i)
            fmt, size = _TYPES.get(typ, ('B', 1))
            if size * cnt <= 4:
                data = raw[12 * i + 8:12 * i + 8 + size * cnt]
            else:
                pos = struct.unpack_from('<I', raw, 12 * i + 8)[0]
                cur = self.f.tell()
                self.f.seek(pos)
                data = self.f.read(size * cnt)
                self.f.seek(cur)
            tags[tag] = data if fmt == 's' else list(struct.unpack('<%d%s' % (cnt, fmt), data))
        return tags

    def _tile(self, i):
        self.f.seek(self.offsets[i])
        data = self.f.read(self.counts[i])
        if self.compression in (8, 32946):
            data = zlib.decompress(data)
        bpp = self.dtype.itemsize
        if self.predictor == 3:  # virgola mobile: differenze sui byte, poi piani di byte dal più significativo
            b = np.frombuffer(data, np.uint8).reshape(self.th, self.tw * bpp)
            b = np.cumsum(b, axis=1, dtype=np.uint8)
            b = b.reshape(self.th, bpp, self.tw).transpose(0, 2, 1)
            return np.ascontiguousarray(b).view('>f4').reshape(self.th, self.tw).astype('<f4')
        a = np.frombuffer(data, self.dtype).reshape(self.th, self.tw)
        if self.predictor == 2:
            a = np.cumsum(a, axis=1, dtype=self.dtype)
        return a

    def read(self, row0=0, col0=0, rows=None, cols=None):
        rows = self.height - row0 if rows is None else rows
        cols = self.width - col0 if cols is None else cols
        out = np.zeros((rows, cols), self.dtype)
        across = (self.width + self.tw - 1) // self.tw
        for ty in range(row0 // self.th, (row0 + rows - 1) // self.th + 1):
            for tx in range(col0 // self.tw, (col0 + cols - 1) // self.tw + 1):
                t = self._tile(ty * across + tx)
                r0, c0 = ty * self.th, tx * self.tw
                rs, re = max(row0, r0), min(row0 + rows, r0 + self.th)
                cs, ce = max(col0, c0), min(col0 + cols, c0 + self.tw)
                out[rs - row0:re - row0, cs - col0:ce - col0] = t[rs - r0:re - r0, cs - c0:ce - c0]
        return out

    def window(self, lat, lon, size_km):
        """Finestra quadrata di size_km centrata su (lat, lon); restituisce dati e passo in metri (x, y)."""
        m_lat = 111320.0
        m_lon = 111320.0 * np.cos(np.radians(lat))
        h_rows = int(size_km * 1000 / (self.dlat * m_lat) / 2)
        h_cols = int(size_km * 1000 / (self.dlon * m_lon) / 2)
        r = int((self.lat0 - lat) / self.dlat)
        c = int((lon - self.lon0) / self.dlon)
        if r - h_rows < 0 or c - h_cols < 0 or r + h_rows > self.height or c + h_cols > self.width:
            raise ValueError('la finestra esce dal riquadro')
        return self.read(r - h_rows, c - h_cols, 2 * h_rows, 2 * h_cols), (self.dlon * m_lon, self.dlat * m_lat)
