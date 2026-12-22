"""build_grenoble.py : le relief, les rues, les batiments, l'eau et le fichier .mfgeo."""
import math

import numpy as np
import pyproj
import pytest
import shapely
from shapely.geometry import Polygon

import build_grenoble as bg
from conftest import GRID, HOUSE, RIVER, FlatGround, rect, run_main
from formats import read_map


@pytest.fixture(scope="module")
def game_map(city, tmp_path_factory):
    out = tmp_path_factory.mktemp("carte") / "grenoble.mfgeo"
    with pytest.MonkeyPatch.context() as mp:
        mp.setattr(bg, "Z0", 0.0)
        run_main(bg, mp, "--cache", city, "--out", out)
    return read_map(out)


def sections(game_map, material):
    found = [s for s in game_map.sections if s.material == material]
    assert found, f"aucune section {material}"
    return found


def faces(section):
    """Normale (repere d'Unreal, face visible) et centre des triangles."""
    a, b, c = (section.p[section.t[:, k]] for k in range(3))
    return -np.cross(b - a, c - a), (a + b + c) / 3.0


# ---------------------------------------------------------------- echelle 1:1

@pytest.mark.parametrize("east, north", [(1000.0, 0.0), (0.0, 1000.0), (-3500.0, 3500.0), (3500.0, -3500.0)])
def test_projection_keeps_real_distances(east, north):
    lon, lat = bg.WGS.transform(bg.E0 + east, bg.N0 + north)
    _, _, real = pyproj.Geod(ellps="GRS80").inv(bg.ORIGIN_LON, bg.ORIGIN_LAT, lon, lat)
    assert math.hypot(east, north) == pytest.approx(real, rel=0.001)


def test_one_metre_is_one_hundred_units_and_north_is_minus_y(monkeypatch):
    monkeypatch.setattr(bg, "Z0", 210.0)
    assert bg.to_ue([[1.0, 2.0, 213.0]]).tolist() == [[100.0, -200.0, 300.0]]


def test_building_keeps_its_real_size(game_map):
    x0, y0, x1, y1 = HOUSE.bounds
    p = np.concatenate([s.p for s in sections(game_map, "wall")])
    near = (p[:, 0] > x0 * 100 - 50) & (p[:, 0] < x1 * 100 + 50) & (-p[:, 1] > y0 * 100 - 50) & (-p[:, 1] < y1 * 100 + 50)
    size = np.ptp(p[near], axis=0) / 100.0
    assert size[:2] == pytest.approx([20.0, 12.0], abs=0.02)
    # 15 m au-dessus du point haut du terrain, plus 0,4 m enterres et la pente (0,2 % sur 20 m).
    assert size[2] == pytest.approx(15.44, abs=0.05)


def test_street_keeps_its_width(game_map):
    p = np.concatenate([s.p for s in sections(game_map, "road")])
    across = p[(np.abs(p[:, 0]) < 3000) & (np.abs(-p[:, 1] - 10000) < 400)]
    assert np.ptp(across[:, 0]) / 100.0 == pytest.approx(bg.ROAD_WIDTH["primary"], abs=0.02)


# ---------------------------------------------------------------- fichier lu par le jeu

def test_header(game_map):
    assert (game_map.version, game_map.lat, game_map.lon) == (2, bg.ORIGIN_LAT, bg.ORIGIN_LON)
    assert game_map.z0 == pytest.approx(210.0, abs=0.5)
    assert dict(game_map.materials) == bg.COLLIDES


def test_each_tile_is_written_in_one_go(game_map):
    """Le jeu construit une dalle des qu'il en voit une autre : ses sections doivent se suivre."""
    order = [s.tile for s in game_map.sections]
    changes = [t for k, t in enumerate(order) if k == 0 or order[k - 1] != t]
    assert len(changes) == len(set(changes))


@pytest.mark.parametrize("material", ["road", "roof", "water"])
def test_flat_surfaces_face_up(game_map, material):
    for s in sections(game_map, material):
        assert (faces(s)[0][:, 2] >= 0).all()


def test_walls_face_outwards(game_map):
    centre = np.array([HOUSE.centroid.x * 100, -HOUSE.centroid.y * 100])
    seen = 0
    for s in sections(game_map, "wall"):
        normal, middle = faces(s)
        away = middle[:, :2] - centre
        mine = (np.abs(away[:, 0]) < 1050) & (np.abs(away[:, 1]) < 650)
        assert (np.einsum("ij,ij->i", normal[mine][:, :2], away[mine]) > 0).all()
        seen += mine.sum()
    assert seen == 8


def test_tunnel_and_underground_building_are_not_drawn(game_map):
    road = np.concatenate([s.p for s in sections(game_map, "road")])
    assert (-road[:, 1]).min() > -45000
    wall = np.concatenate([s.p for s in sections(game_map, "wall")])
    assert not ((wall[:, 0] < -3900) & (wall[:, 0] > -6100) & (-wall[:, 1] > 5900) & (-wall[:, 1] < 8100)).any()


def test_bridge_stays_above_the_river(game_map):
    road = np.concatenate([s.p for s in sections(game_map, "road")])
    water = np.concatenate([s.p for s in sections(game_map, "water")])
    over = road[(-road[:, 1] > RIVER.bounds[1] * 100) & (-road[:, 1] < RIVER.bounds[3] * 100)]
    assert len(over)
    for x, _, z in over:
        assert z > water[np.argmin(np.abs(water[:, 0] - x)), 2]


def test_spawn_is_on_a_street(game_map):
    x, y, z, _ = game_map.spawn
    assert min(abs(x / 100 - g) for g in GRID) < 0.1 or min(abs(y / 100 - g) for g in GRID) < 0.1
    assert 60.0 < z < 200.0


def test_lamps_stand_clear(game_map):
    lamps = game_map.lamps
    assert len(lamps) > 20
    at = shapely.points(lamps[:, 0] / 100.0, -lamps[:, 1] / 100.0)
    assert (shapely.distance(at, HOUSE) >= 0.49).all()
    gaps = np.linalg.norm(lamps[:, None, :2] - lamps[None, :, :2], axis=2) + np.eye(len(lamps)) * 1e9
    assert gaps.min() / 100.0 >= bg.LAMP_MIN_GAP - 0.01


# ---------------------------------------------------------------- morceaux du calcul

def test_ground_height_follows_the_mesh_triangles():
    ter = bg.Terrain.__new__(bg.Terrain)
    ter.n = int(round(2 * bg.TERRAIN_HALF / bg.GRID)) + 1
    ter.z = ter.raw = np.random.default_rng(1).uniform(0.0, 30.0, (ter.n, ter.n))
    i, j = 300, 412
    x, y = -bg.TERRAIN_HALF + bg.GRID * i, -bg.TERRAIN_HALF + bg.GRID * j
    corners = ter.height(np.array([x, x + bg.GRID, x + bg.GRID, x]), np.array([y, y, y + bg.GRID, y + bg.GRID]))
    assert corners == pytest.approx([ter.z[j, i], ter.z[j, i + 1], ter.z[j + 1, i + 1], ter.z[j + 1, i]])
    # Les deux triangles de build_terrain : (a, b, c) sous la diagonale, (a, c, d) au-dessus.
    a, b, c, d = corners
    assert ter.height(x + 20.0, y + 5.0) == pytest.approx(0.2 * a + 0.6 * b + 0.2 * c)
    assert ter.height(x + 5.0, y + 20.0) == pytest.approx(0.2 * a + 0.2 * c + 0.6 * d)


def test_range_mask():
    frac = np.linspace(0.0, 1.0, 5)
    flags = [{"values": ["is_bridge"], "between": [0.25, 0.5]}, {"values": ["is_tunnel"], "between": None}, {"values": None}]
    assert bg.range_mask(frac, flags, "is_bridge").tolist() == [False, True, True, False, False]
    assert bg.range_mask(frac, flags, "is_tunnel").all()
    assert not bg.range_mask(frac, None, "is_bridge").any()


def test_building_height_order_of_sources():
    height = lambda h, floors, cls: bg.building_height(h, floors, cls, 200.0, 0.0, 0.0, "id")
    assert height(12.5, 9, "church") == 12.5
    assert height(None, 4, "church") == pytest.approx(13.4)
    assert height(float("nan"), None, "church") == pytest.approx(20.0, rel=0.16)
    assert height(None, None, None) == height(None, None, None)


def test_roof_with_a_courtyard_keeps_the_hole(monkeypatch):
    monkeypatch.setattr(bg, "Z0", 0.0)
    mesh = bg.Mesh()
    poly = Polygon(rect(0, 0, 30, 30).exterior.coords, [rect(10, 10, 20, 20).exterior.coords])
    bg.tri_poly(mesh, poly, 5.0, "roof", (0, 0), 6.0)
    s = mesh.sections[((0, 0), bg.MAT["roof"])]
    p, t = np.concatenate(s["p"]) / 100.0, np.concatenate(s["t"])
    a, b, c = (p[t[:, k]] for k in range(3))
    assert np.linalg.norm(np.cross(b - a, c - a), axis=1).sum() / 2.0 == pytest.approx(800.0)


def test_lamps_alternate_and_point_at_the_street():
    q = np.array([[0.0, float(y)] for y in range(0, 201, 5)])
    d, t = q[:, 1], np.tile([0.0, 1.0], (len(q), 1))
    lamps = bg.road_lamps(q, d, t, np.full(len(q), 210.2), np.zeros(len(q), bool), 14.0, "primary", FlatGround(), 0, 0)
    assert len(lamps) == 8      # un tous les 26 m, de 13 m a 195 m
    for k, (_, x, _, _, _, yaw, _, _) in enumerate(lamps):
        assert x == pytest.approx(-7.8 if k % 2 == 0 else 7.8)
        assert math.cos(math.radians(yaw)) * x < 0


def test_interrupted_download_leaves_no_broken_file(tmp_path, monkeypatch):
    """Un telechargement coupe ne doit pas laisser un fichier que le prochain lancement croirait complet."""
    import pyarrow as pa
    import pyarrow.dataset as ds
    import pyarrow.fs as pafs

    class Remote:
        def to_table(self, **_):
            return pa.table({"id": ["a"]})

    def cut(table, path, *_, **__):
        with open(path, "wb") as f:
            f.write(b"PAR1 debut")
        raise OSError("connexion coupee")

    (tmp_path / "dem_N45E005.tif").write_bytes(b"relief")
    monkeypatch.setattr(pafs, "S3FileSystem", lambda **_: None)
    monkeypatch.setattr(ds, "dataset", lambda *_, **__: Remote())
    monkeypatch.setattr(bg.pq, "write_table", cut)
    with pytest.raises(OSError):
        bg.fetch(str(tmp_path))
    assert not list(tmp_path.glob("*.parquet"))
