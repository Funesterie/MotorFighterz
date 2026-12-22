"""Une petite ville inventee, dans les memes fichiers que le cache des generateurs (relief, rues, batiments, eau) :
les vrais scripts tournent dessus sans reseau ni donnees telechargees."""
import os
import sys
from pathlib import Path

import numpy as np
import pyarrow as pa
import pyarrow.parquet as pq
import pytest
import shapely
from shapely.geometry import LineString, Polygon

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import build_grenoble as bg     # noqa: E402

ALTITUDE = 210.0
RULE = pa.struct([("access_type", pa.string()), ("between", pa.list_(pa.float64())),
                  ("when", pa.struct([("heading", pa.string()), ("mode", pa.list_(pa.string()))]))])
LIMIT = pa.struct([("between", pa.list_(pa.float64())),
                   ("max_speed", pa.struct([("value", pa.int32()), ("unit", pa.string())])),
                   ("when", pa.struct([("heading", pa.string()), ("mode", pa.list_(pa.string()))]))])
FLAG = pa.struct([("values", pa.list_(pa.string())), ("between", pa.list_(pa.float64()))])


class FlatGround:
    """Un relief plat a l'altitude de l'origine, pour les tests qui n'ont besoin que des rues."""
    z0 = ALTITUDE

    def height(self, x, y, surface=False):
        return np.full(np.shape(np.asarray(x, float)), ALTITUDE)


def to_wkb(geom):
    """Geometrie en metres (est, nord) depuis la place Victor-Hugo -> WKB en longitude / latitude."""
    def f(xy):
        return np.c_[bg.WGS.transform(xy[:, 0] + bg.E0, xy[:, 1] + bg.N0)]
    return shapely.to_wkb(shapely.transform(geom, f))


def write_roads(cache, roads):
    """roads : dictionnaires points, cls, et au choix name, flags, access, limits, subclass."""
    ids = [r.get("id", f"r{i}") for i, r in enumerate(roads)]
    pq.write_table(pa.table({
        "id": ids,
        "geometry": pa.array([to_wkb(LineString(r["points"])) for r in roads], pa.binary()),
        "subtype": ["road"] * len(roads),
        "class": pa.array([r["cls"] for r in roads], pa.string()),
        "road_flags": pa.array([r.get("flags") for r in roads], pa.list_(FLAG)),
    }), os.path.join(cache, "roads.parquet"))
    pq.write_table(pa.table({
        "id": ids, "name": pa.array([r.get("name") for r in roads], pa.string()),
    }), os.path.join(cache, "road_names.parquet"))
    pq.write_table(pa.table({
        "id": ids, "subclass": pa.array([r.get("subclass") for r in roads], pa.string()),
        "access_restrictions": pa.array([r.get("access") for r in roads], pa.list_(RULE)),
        "speed_limits": pa.array([r.get("limits") for r in roads], pa.list_(LIMIT)),
    }), os.path.join(cache, "road_rules.parquet"))


def write_buildings(cache, buildings):
    """buildings : dictionnaires geom, et au choix height, floors, cls, underground."""
    pq.write_table(pa.table({
        "id": [f"b{i}" for i in range(len(buildings))],
        "geometry": pa.array([to_wkb(b["geom"]) for b in buildings], pa.binary()),
        "height": pa.array([b.get("height") for b in buildings], pa.float64()),
        "num_floors": pa.array([b.get("floors") for b in buildings], pa.int32()),
        "class": pa.array([b.get("cls") for b in buildings], pa.string()),
        "is_underground": pa.array([b.get("underground", False) for b in buildings], pa.bool_()),
    }), os.path.join(cache, "buildings.parquet"))


def write_water(cache, polygons):
    pq.write_table(pa.table({
        "id": [f"w{i}" for i in range(len(polygons))],
        "geometry": pa.array([to_wkb(p) for p in polygons], pa.binary()),
        "subtype": ["river"] * len(polygons), "class": ["river"] * len(polygons),
    }), os.path.join(cache, "water.parquet"))


def write_ground(cache, slope=0.0):
    """Relief : un plan qui monte vers l'est de `slope` metre par metre."""
    import rasterio
    from rasterio.transform import from_origin
    west, north, step = 5.58, 45.30, 1.0 / 1200.0
    cols, rows = 350, 270
    lon = west + (np.arange(cols) + 0.5) * step
    metres = (lon - bg.ORIGIN_LON) * 78600.0
    z = np.tile(ALTITUDE + slope * metres, (rows, 1)).astype("float32")
    with rasterio.open(os.path.join(cache, "dem_N45E005.tif"), "w", driver="GTiff", width=cols, height=rows, count=1,
                       dtype="float32", crs="EPSG:4326", transform=from_origin(west, north, step, step)) as d:
        d.write(z, 1)


def rect(x0, y0, x1, y1):
    return Polygon([(x0, y0), (x1, y0), (x1, y1), (x0, y1)])


GRID = [-400.0, -200.0, 0.0, 200.0, 400.0]
HOUSE = rect(40.0, 60.0, 60.0, 72.0)            # 20 m x 12 m, 15 m de haut
RIVER = rect(-700.0, 250.0, 700.0, 330.0)


def city_roads():
    """Un quadrillage de 200 m : avenues nord-sud (secondary), rues est-ouest (residential), un pont, un tunnel."""
    roads = []
    for x in GRID:
        cls = "primary" if x == 0.0 else "secondary"
        roads.append(dict(points=[(x, y) for y in GRID[:-1]], cls=cls, name=f"Avenue {x:.0f}"))
        roads.append(dict(points=[(x, 200.0), (x, 240.0), (x, 340.0), (x, 400.0)], cls=cls, name=f"Avenue {x:.0f}",
                          id=f"pont{x:.0f}", flags=[{"values": ["is_bridge"], "between": [0.2, 0.7]}]))
    for y in GRID:
        # La rue du sud est a sens unique vers l'est, limitee a 20.
        south = y == -400.0
        roads.append(dict(points=[(x, y) for x in GRID], cls="residential", name=f"Rue {y:.0f}",
                          access=[{"access_type": "denied", "when": {"heading": "backward"}}] if south else None,
                          limits=[{"max_speed": {"value": 20, "unit": "km/h"}}] if south else None))
    roads.append(dict(points=[(-300.0, -600.0), (300.0, -600.0)], cls="tertiary", id="tunnel",
                      flags=[{"values": ["is_tunnel"], "between": None}]))
    return roads


@pytest.fixture(scope="session")
def city(tmp_path_factory):
    """Le dossier cache de la petite ville."""
    cache = tmp_path_factory.mktemp("cache")
    write_roads(cache, city_roads())
    fronts = [dict(geom=rect(x + 8.0, y + 8.0, x + 40.0, y + 20.0), cls="apartments")
              for x in GRID[:-1] for y in GRID[:-2]]
    write_buildings(cache, [dict(geom=HOUSE, height=15.0), dict(geom=rect(-60, 60, -40, 80), underground=True)] + fronts)
    write_water(cache, [RIVER])
    write_ground(cache, slope=0.002)
    return cache


@pytest.fixture
def flat():
    return FlatGround()


def run_main(module, monkeypatch, *args):
    """Lance le main() d'un generateur comme en ligne de commande."""
    monkeypatch.setattr(sys, "argv", [module.__name__ + ".py"] + [str(a) for a in args])
    # circulation regle l'encodage de la sortie, que pytest remplace.
    if not hasattr(sys.stdout, "reconfigure"):
        monkeypatch.setattr(sys.stdout, "reconfigure", lambda **_: None, raising=False)
    module.main()
