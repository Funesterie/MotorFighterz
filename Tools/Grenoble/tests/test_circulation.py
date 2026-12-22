"""build_grenoble_circulation.py : sens uniques, voies, carrefours et stationnement."""
import json

import numpy as np
import pytest
import shapely

import build_grenoble as bg
import build_grenoble_circulation as bt
from conftest import GRID, run_main


@pytest.fixture(scope="module")
def traffic(city, tmp_path_factory):
    out = tmp_path_factory.mktemp("circulation") / "grenoble_circulation.json"
    with pytest.MonkeyPatch.context() as mp:
        run_main(bt, mp, "--cache", city, "--out", out, "--preview", out.with_suffix(".png"))
    assert out.with_suffix(".png").read_bytes().startswith(b"\x89PNG")
    return json.loads(out.read_text(encoding="utf-8"))


def points(lane):
    return np.array(lane[6]).reshape(-1, 3) / 10.0


def test_file_is_what_the_game_accepts(traffic):
    lanes, nxt, junctions = traffic["lanes"], traffic["next"], traffic["junctions"]
    assert traffic["format"].startswith("NOSSEN Grenoble circulation")
    assert len(lanes) == len(nxt) > 40
    for speed, rank, junction, stop, width, oneway, xyz in lanes:
        assert speed > 0 and 1 <= rank <= 8 and -1 <= junction < len(junctions) and stop >= 0 and width > 0
        assert oneway in (0, 1) and len(xyz) >= 6 and len(xyz) % 3 == 0
    for j, (_, _, radius, groups) in enumerate(junctions):
        assert radius > 0 and len(groups) >= 2
        members = [k for g in groups for k in g]
        assert len(members) == len(set(members)) and all(lanes[k][2] == j for k in members)


def test_every_lane_leads_everywhere(traffic):
    """Une voiture ne reste jamais coincee : de n'importe quelle voie, on rejoint toutes les autres."""
    nxt = traffic["next"]
    back = [[] for _ in nxt]
    for a, to in enumerate(nxt):
        assert to and all(0 <= b < len(nxt) for b in to)
        for b in to:
            back[b].append(a)
    for graph in (nxt, back):
        seen, todo = {0}, [0]
        while todo:
            for b in graph[todo.pop()]:
                if b not in seen:
                    seen.add(b)
                    todo.append(b)
        assert len(seen) == len(nxt)


def test_cars_keep_right(traffic):
    for lane in traffic["lanes"]:
        if lane[5]:
            continue
        p = points(lane)[:, :2]
        mid = p[len(p) // 2]
        t = p[-1] - p[0]
        # L'axe de la rue : la ligne du quadrillage parallele a la voie la plus proche.
        k = 0 if abs(t[1]) > abs(t[0]) else 1
        axis = mid.copy()
        axis[k] = min(GRID, key=lambda g: abs(g - mid[k]))
        assert np.dot(mid - axis, [t[1], -t[0]]) > 0


def test_one_way_street_and_its_limit(traffic):
    south = [l for l in traffic["lanes"] if np.abs(points(l)[:, 1] + 400.0).max() < 4.0]
    assert len(south) == 4
    for lane in south:
        p = points(lane)
        assert lane[0] == 20 and lane[5] == 1 and p[-1, 0] > p[0, 0]


def test_parking_is_off_the_streets_and_walls(traffic, city):
    import pyarrow.parquet as pq
    spots = traffic["parking"]
    assert spots
    at = shapely.points(np.array([[s[0], s[1]] for s in spots]) / 10.0)
    walls = bg.project_geom(shapely.from_wkb(pq.read_table(city / "buildings.parquet")["geometry"].to_pylist()))
    assert shapely.distance(at[:, None], walls[None, :]).min() > 1.0
    for s in spots:
        assert min(abs(s[1] / 10.0 - g) for g in GRID) > bg.ROAD_WIDTH["residential"] / 2.0
        assert 0 <= s[3] < 3600 and s[4] in (0, 1)


def deny(**when):
    return {"access_type": "denied", "when": when or None}


@pytest.mark.parametrize("access, expected", [
    (None, (True, True)),
    ([deny()], (False, False)),
    ([deny(heading="backward")], (True, False)),
    ([deny(heading="forward", mode=["motor_vehicle"])], (False, True)),
    ([deny(heading="backward", mode=["bicycle"])], (True, True)),
    ([deny(heading="backward", during="Mo-Fr")], (True, True)),
    ([{"access_type": "allowed", "when": {"heading": "backward"}}], (True, True)),
    ([{"access_type": "denied", "between": [0.0, 0.1], "when": None}], (True, True)),
])
def test_car_rules_directions(access, expected):
    assert bt.car_rules(access, None)[:2] == expected


def test_car_rules_speed():
    speed = lambda value, unit="km/h", **more: {"max_speed": {"value": value, "unit": unit}, **more}
    assert bt.car_rules(None, None)[2] is None
    assert bt.car_rules(None, [speed(50), speed(30)])[2] == 30
    assert bt.car_rules(None, [speed(20, "mph")])[2] == pytest.approx(32.18)
    assert bt.car_rules(None, [speed(10, between=[0.0, 0.5]), speed(10, when={"mode": ["hgv"]})])[2] is None
