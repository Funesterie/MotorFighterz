"""build_grenoble_lieux.py : tous les lieux du jeu, cales sur des rues voisines."""
import json
import math

import numpy as np
import pytest
import shapely
from shapely.geometry import Point

import build_grenoble as bg
import build_grenoble_lieux as bl
from conftest import rect, run_main, write_buildings, write_ground, write_roads, write_water

TABLES = {"dealer": bl.DEALERS, "station": bl.STATIONS, "taxi": bl.TAXI, "delivery": bl.DELIVERY,
          "supplier": bl.SUPPLIERS, "police": bl.POLICE}


def expected():
    """identifiant -> (genre, est, nord, rue imposee ou None)."""
    out = {}
    for kind, rows in TABLES.items():
        for row in rows:
            east, north = [v for v in row if isinstance(v, (int, float))]
            out[row[0]] = (kind, east, north, row[2] if kind in ("delivery", "supplier", "police") else None)
    for kind, ident, *_, east, north in bl.SHOPS:
        out[ident] = (kind, east, north, None)
    return out


@pytest.fixture(scope="module")
def places(tmp_path_factory):
    cache = tmp_path_factory.mktemp("cache_lieux")
    want = expected()
    # Une rue est-ouest 15 m au sud de chaque lieu, et une facade qui oblige le stand a rester sur le trottoir.
    write_roads(cache, [dict(points=[(e - 60, n - 15), (e + 60, n - 15)], cls="residential", name=street or "Autre rue")
                        for _, e, n, street in want.values()])
    write_buildings(cache, [dict(geom=rect(e - 5, n - 5, e + 5, n + 5)) for _, e, n, _ in want.values()])
    write_water(cache, [rect(-3500, 3300, -3400, 3400)])
    write_ground(cache)
    out = cache / "grenoble_lieux.json"
    with pytest.MonkeyPatch.context() as mp:
        run_main(bl, mp, "--cache", cache, "--out", out)
    return json.loads(out.read_text(encoding="utf-8"))["places"]


def test_every_place_is_written_once(places):
    want = expected()
    assert sum(len(rows) for rows in TABLES.values()) + len(bl.SHOPS) == len(want), "identifiant en double"
    assert sorted(p["id"] for p in places) == sorted(want)
    assert all(p["kind"] == want[p["id"]][0] for p in places)


def test_places_are_in_the_city():
    for ident, (_, east, north, _) in expected().items():
        assert max(abs(east), abs(north)) < bg.CITY_HALF, ident


def test_place_is_on_the_right_hand_side(places):
    """On roule a droite : le stand est a droite du sens de marche, tourne vers la rue."""
    for p in places:
        ahead = np.array([math.cos(math.radians(p["yaw"])), -math.sin(math.radians(p["yaw"]))])
        side = np.array(p["stand"][:2]) - np.array(p["road"][:2])
        assert np.dot(side, [ahead[1], -ahead[0]]) > 0.5, p["id"]
        facing = np.array([math.cos(math.radians(p["standYaw"])), -math.sin(math.radians(p["standYaw"]))])
        assert np.dot(facing, side) < 0, p["id"]


def test_stand_is_off_the_road_and_near_its_place(places):
    want = expected()
    for p in places:
        _, east, north, _ = want[p["id"]]
        assert p["snapM"] <= bl.MAX_SNAP_STREET_M
        assert math.dist(p["stand"][:2], (east, north)) < 90.0, p["id"]


def test_named_street_must_exist(flat):
    roads = [bl.Road(np.array([[-50.0, 0.0], [50.0, 0.0]]), np.full(2, 210.15), "residential", 8.0, "Rue A")]
    tree = shapely.STRtree([r.line for r in roads])
    args = ("delivery", "x", "X", 0, 10, roads, tree, [], shapely.STRtree([]), flat, flat.z0, [])
    item = bl.place(*args, street="Rue A")
    assert item["snapM"] == 10.0 and item["stand"][1] > 4.0     # du cote du lieu, au nord de la rue
    with pytest.raises(RuntimeError, match="Rue B"):
        bl.place(*args, street="Rue B")


def test_stand_avoids_a_building(flat):
    roads = [bl.Road(np.array([[-50.0, 0.0], [50.0, 0.0]]), np.full(2, 210.15), "residential", 8.0)]
    wall = [rect(-20, 6.8, 20, 20)]
    item = bl.place("dealer", "x", "X", 0, 10, roads, shapely.STRtree([r.line for r in roads]), wall,
                    shapely.STRtree(wall), flat, flat.z0, [])
    assert not Point(item["stand"][:2]).buffer(1.39).intersects(wall[0])
