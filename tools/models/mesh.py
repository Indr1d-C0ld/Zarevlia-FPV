"""Mesh procedurali per i modelli di Zarevlia FPV e scrittura in glTF binario (.glb), che Unreal importa da sé.

Una Mesh raccoglie triangoli per materiale (una sezione per materiale, che in Unreal diventa uno slot). Le forme di base
si aggiungono con una trasformazione (posizione, rotazione attorno a z e scala) e sono in metri, con z verso l'alto.
Le normali sono piatte per le forme a spigoli (edifici) o morbide per quelle tonde (tronchi, chiome). Le coordinate UV
sono proiezioni planari in metri, per le texture di dettaglio future.

Conversione verso Unreal: glTF è destrorso con y verso l'alto; qui si scrive (x, z, −y), che l'importatore di Unreal
riporta a x avanti, y destra, z su (in cm)."""
import json, struct
import numpy as np


def rot_z(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1.0]])


def rot_x(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[1.0, 0, 0], [0, c, -s], [0, s, c]])


def rot_y(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[c, 0, s], [0, 1.0, 0], [-s, 0, c]])


class Mesh:
    def __init__(self):
        self.sections = {}     # materiale → (lista di vertici, lista di normali, lista di indici)

    def _sec(self, mat):
        return self.sections.setdefault(mat, ([], [], []))

    def add(self, mat, verts, faces, smooth=False, R=None, t=(0, 0, 0)):
        """Aggiunge un poliedro: verts (N×3), faces (liste di indici, poligoni convessi in senso antiorario visti da
        fuori). Con smooth le normali sono la media delle facce adiacenti, altrimenti piatte per faccia."""
        V = np.asarray(verts, float)
        if R is not None:
            V = V @ np.asarray(R).T
        V = V + np.asarray(t, float)
        P, N, I = self._sec(mat)
        base = sum(len(p) for p in P)
        if smooth:
            vn = np.zeros_like(V)
            for f in faces:
                n = np.cross(V[f[1]] - V[f[0]], V[f[2]] - V[f[0]])
                vn[list(f)] += n
            vn /= np.maximum(np.linalg.norm(vn, axis=1, keepdims=True), 1e-12)
            P.append(V)
            N.append(vn)
            for f in faces:
                for k in range(1, len(f) - 1):
                    I.append((base + f[0], base + f[k], base + f[k + 1]))
        else:
            for f in faces:
                pts = V[list(f)]
                n = np.cross(pts[1] - pts[0], pts[2] - pts[0])
                n /= max(np.linalg.norm(n), 1e-12)
                P.append(pts)
                N.append(np.tile(n, (len(f), 1)))
                for k in range(1, len(f) - 1):
                    I.append((base, base + k, base + k + 1))
                base += len(f)

    # ---- Forme di base (centrate sull'origine salvo indicazione, poi trasformate).
    def box(self, mat, size, center=(0, 0, 0), yaw=0.0, R=None):
        sx, sy, sz = np.asarray(size, float) / 2
        v = [(-sx, -sy, -sz), (sx, -sy, -sz), (sx, sy, -sz), (-sx, sy, -sz), (-sx, -sy, sz), (sx, -sy, sz), (sx, sy, sz), (-sx, sy, sz)]
        f = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]
        self.add(mat, v, f, R=R if R is not None else rot_z(yaw), t=center)

    def prism(self, mat, profile, length, center=(0, 0, 0), yaw=0.0):
        """Prisma: profilo (lista di punti (y, z) in senso antiorario) estruso lungo x per la lunghezza data."""
        n = len(profile)
        h = length / 2
        v = [(-h, y, z) for y, z in profile] + [(h, y, z) for y, z in profile]
        f = [tuple(range(n - 1, -1, -1)), tuple(range(n, 2 * n))]
        f += [(k, (k + 1) % n, n + (k + 1) % n, n + k) for k in range(n)]
        self.add(mat, v, f, R=rot_z(yaw), t=center)

    def cylinder(self, mat, r0, r1, height, segs=10, center=(0, 0, 0), R=None, smooth=True, caps=True, jitter=0.0, rng=None):
        """Tronco di cono lungo z, dalla base (z=0) alla cima (z=height), raggi r0 e r1."""
        a = np.linspace(0, 2 * np.pi, segs, endpoint=False)
        jr = (1 + jitter * rng.uniform(-1, 1, segs)) if jitter and rng is not None else np.ones(segs)
        v = [(r0 * jr[k] * np.cos(a[k]), r0 * jr[k] * np.sin(a[k]), 0) for k in range(segs)]
        v += [(r1 * jr[k] * np.cos(a[k]), r1 * jr[k] * np.sin(a[k]), height) for k in range(segs)]
        side = [(k, (k + 1) % segs, segs + (k + 1) % segs, segs + k) for k in range(segs)]
        self.add(mat, v, side, smooth=smooth, R=R, t=center)
        if caps:
            vv = np.asarray(v)
            if R is not None:
                vv = vv @ np.asarray(R).T
            vv = vv + np.asarray(center)
            self.add(mat, vv, [tuple(range(segs - 1, -1, -1))])
            if r1 > 1e-6:
                self.add(mat, vv, [tuple(range(segs, 2 * segs))])

    def cone(self, mat, r, height, segs=10, center=(0, 0, 0), R=None, jitter=0.0, rng=None, smooth=True):
        a = np.linspace(0, 2 * np.pi, segs, endpoint=False)
        jr = (1 + jitter * rng.uniform(-1, 1, segs)) if jitter and rng is not None else np.ones(segs)
        v = [(r * jr[k] * np.cos(a[k]), r * jr[k] * np.sin(a[k]), 0) for k in range(segs)] + [(0, 0, height)]
        f = [(k, (k + 1) % segs, segs) for k in range(segs)] + [tuple(range(segs - 1, -1, -1))]
        self.add(mat, v, f, smooth=smooth, R=R, t=center)

    def blob(self, mat, radii, center=(0, 0, 0), rings=6, segs=10, rng=None, bumps=0.15, R=None):
        """Ellissoide deformato da un rumore a bassa frequenza (chiome, cespugli, macerie)."""
        rx, ry, rz = radii
        th = np.linspace(0, np.pi, rings + 1)
        ph = np.linspace(0, 2 * np.pi, segs, endpoint=False)
        k = rng.normal(0, 1, (3, 4)) if rng is not None else np.zeros((3, 4))
        v = []
        for i, t in enumerate(th):
            for j, p in enumerate(ph if 0 < i < rings else ph[:1]):
                d = np.array([np.sin(t) * np.cos(p), np.sin(t) * np.sin(p), np.cos(t)])
                n = 1 + bumps * np.tanh(k[0, 0] * d[0] + k[0, 1] * d[1] + k[0, 2] * d[2] + 0.6 * np.sin(3 * p + k[1, 0]) * np.sin(2 * t + k[1, 1]))
                v.append((rx * d[0] * n, ry * d[1] * n, rz * d[2] * n))
        f = []
        for j in range(segs):                          # calotta superiore
            f.append((0, 1 + (j + 1) % segs, 1 + j))
        for i in range(1, rings - 1):
            a0, b0 = 1 + (i - 1) * segs, 1 + i * segs
            for j in range(segs):
                f.append((a0 + j, a0 + (j + 1) % segs, b0 + (j + 1) % segs, b0 + j))
        last = len(v) - 1
        a0 = 1 + (rings - 2) * segs
        for j in range(segs):                          # calotta inferiore
            f.append((a0 + j, a0 + (j + 1) % segs, last))
        f = [tuple(reversed(x)) for x in f]            # verso esterno
        self.add(mat, v, f, smooth=True, R=R, t=center)

    def merge(self, other, R=None, t=(0, 0, 0)):
        for mat, (P, N, I) in other.sections.items():
            if not P:
                continue
            V = np.concatenate(P)
            Nn = np.concatenate(N)
            if R is not None:
                V = V @ np.asarray(R).T
                Nn = Nn @ np.asarray(R).T
            V = V + np.asarray(t)
            p2, n2, i2 = self._sec(mat)
            base = sum(len(p) for p in p2)
            p2.append(V)
            n2.append(Nn)
            i2.extend((a + base, b + base, c + base) for a, b, c in I)

    def triangles(self):
        return sum(len(s[2]) for s in self.sections.values())

    def bounds(self):
        V = np.concatenate([np.concatenate(s[0]) for s in self.sections.values() if s[0]])
        return V.min(axis=0), V.max(axis=0)

    # ---- glTF binario.
    def write_glb(self, path, name='mesh'):
        bin_chunks, views, accessors, prims, materials = [], [], [], [], []
        off = 0

        def push(arr, target, comp, typ):
            nonlocal off
            b = arr.tobytes()
            pad = (-len(b)) % 4
            bin_chunks.append(b + b'\0' * pad)
            views.append({'buffer': 0, 'byteOffset': off, 'byteLength': len(b), 'target': target})
            acc = {'bufferView': len(views) - 1, 'componentType': comp, 'count': int(arr.shape[0]), 'type': typ}
            if typ == 'VEC3' and comp == 5126:
                acc['min'] = arr.min(axis=0).tolist()
                acc['max'] = arr.max(axis=0).tolist()
            accessors.append(acc)
            off += len(b) + pad
            return len(accessors) - 1

        for mat, (P, N, I) in self.sections.items():
            if not I:
                continue
            V = np.concatenate(P).astype(np.float32)
            Nn = np.concatenate(N).astype(np.float32)
            # UV planari in metri, sull'asse dominante della normale.
            ax = np.argmax(np.abs(Nn), axis=1)
            uv = np.where(ax[:, None] == 0, V[:, [1, 2]], np.where(ax[:, None] == 1, V[:, [0, 2]], V[:, [0, 1]])).astype(np.float32)
            to_gltf = lambda a: np.column_stack([a[:, 0], a[:, 2], -a[:, 1]]).astype(np.float32)
            ia = push(np.asarray(I, np.uint32).ravel(), 34963, 5125, 'SCALAR')
            pa = push(to_gltf(V), 34962, 5126, 'VEC3')
            na = push(to_gltf(Nn), 34962, 5126, 'VEC3')
            ua = push(uv, 34962, 5126, 'VEC2')
            materials.append({'name': mat, 'pbrMetallicRoughness': {'baseColorFactor': [0.5, 0.5, 0.5, 1], 'metallicFactor': 0, 'roughnessFactor': 0.9}})
            prims.append({'attributes': {'POSITION': pa, 'NORMAL': na, 'TEXCOORD_0': ua}, 'indices': ia, 'material': len(materials) - 1})
        binary = b''.join(bin_chunks)
        gltf = {'asset': {'version': '2.0', 'generator': 'Melchior tools/models'}, 'scene': 0, 'scenes': [{'nodes': [0]}],
                'nodes': [{'mesh': 0, 'name': name}], 'meshes': [{'name': name, 'primitives': prims}], 'materials': materials,
                'buffers': [{'byteLength': len(binary)}], 'bufferViews': views, 'accessors': accessors}
        js = json.dumps(gltf, separators=(',', ':')).encode()
        js += b' ' * ((-len(js)) % 4)
        with open(path, 'wb') as f:
            f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(binary)))
            f.write(struct.pack('<II', len(js), 0x4E4F534A) + js)
            f.write(struct.pack('<II', len(binary), 0x004E4942) + binary)
