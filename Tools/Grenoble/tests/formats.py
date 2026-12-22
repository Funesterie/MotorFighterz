"""Lecture des fichiers binaires des generateurs, avec les memes refus que le jeu (MFGrenobleMap.cpp et
MFGrenobleRoadPaint.cpp)."""
import struct
from types import SimpleNamespace

import numpy as np


class Reader:
    def __init__(self, data):
        self.data, self.pos = data, 0

    def take(self, n):
        assert self.pos + n <= len(self.data), "fichier tronque"
        out = self.data[self.pos:self.pos + n]
        self.pos += n
        return out

    def read(self, fmt):
        return struct.unpack("<" + fmt, self.take(struct.calcsize("<" + fmt)))

    def array(self, dtype, count, width):
        return np.frombuffer(self.take(np.dtype(dtype).itemsize * count * width), dtype).reshape(count, width)


def read_map(path):
    r = Reader(path.read_bytes())
    assert r.take(4) == b"MFGM"
    version, = r.read("I")
    assert version in (1, 2)
    lat, lon, z0 = r.read("3d")
    spawn = r.read("4f")
    materials = []
    for _ in range(r.read("I")[0]):
        name = r.take(r.read("B")[0]).decode("ascii")
        materials.append((name, r.read("B")[0]))
    sections = []
    for _ in range(r.read("I")[0]):
        x, y, material, count = r.read("iiII")
        p, n, uv = r.array("<f4", count, 3), r.array("<i1", count, 3), r.array("<f4", count, 2)
        indices, = r.read("I")
        assert indices % 3 == 0 and material < len(materials)
        t = r.array("<u4", indices // 3, 3)
        assert len(t) and t.max() < count and np.isfinite(p).all() and np.isfinite(uv).all()
        sections.append(SimpleNamespace(tile=(x, y), material=materials[material][0], p=p.astype(float), n=n, uv=uv, t=t))
    lamps = r.array("<f4", r.read("I")[0], 5) if version >= 2 else None
    assert r.pos == len(r.data), "octets en trop a la fin"
    return SimpleNamespace(version=version, lat=lat, lon=lon, z0=z0, spawn=spawn, materials=materials, sections=sections,
                           lamps=lamps)


def read_paint(path):
    data = path.read_bytes()
    r = Reader(data)
    assert 24 <= len(data) <= 12 * 1024 * 1024 and r.take(4) == b"MFRM"
    version, count, dashes, solid, ribbons = r.read("5I")
    assert version == 1 and 1 <= count <= 600
    tiles = {}
    for _ in range(count):
        x, y, vertices, indices = r.read("iiII")
        assert abs(x) <= 20 and abs(y) <= 20 and (x, y) not in tiles
        assert 3 <= vertices <= 75000 and 3 <= indices <= 270000 and indices % 3 == 0
        p, t = r.array("<f4", vertices, 3), r.array("<u4", indices // 3, 3)
        assert np.isfinite(p).all() and np.abs(p[:, :2]).max() <= 380000 and np.abs(p[:, 2]).max() <= 200000
        assert t.max() < vertices
        tiles[(x, y)] = (p.astype(float), t)
    assert r.pos == len(data), "octets en trop a la fin"
    return SimpleNamespace(tiles=tiles, dashes=dashes, solid=solid, ribbons=ribbons)
