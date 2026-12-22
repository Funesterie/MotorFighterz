"""build_grenoble_tram.py : le graphe des voies et une ligne complete sur une voie inventee."""
import math

import numpy as np
import pyarrow as pa
import pyarrow.parquet as pq
import pytest
from shapely.geometry import LineString

import build_grenoble_tram as bt
from conftest import FLAG, to_wkb


def make_tracks(tmp_path, lines):
    path = tmp_path / "rails.parquet"
    pq.write_table(pa.table({
        "geometry": pa.array([to_wkb(LineString(l)) for l in lines], pa.binary()), "class": ["tram"] * len(lines),
        "rail_flags": pa.array([None] * len(lines), pa.list_(FLAG))}), path)
    return bt.Tracks(path)


def station(tracks, name, x, y):
    s = bt.Station(name)
    link, at, _ = tracks.snap(x, y)
    s.positions.append((x, y, link, at))
    return [s]


@pytest.fixture
def straight(tmp_path):
    """Voie unique de 600 m, avec une branche qui ne se prend que vers l'est."""
    return make_tracks(tmp_path, [[(0, 0), (300, 0), (600, 0)], [(300, 0), (400, 20), (600, 60)]])


def test_switch_is_not_taken_backwards(straight):
    east, branch = straight.snap(500, 0), straight.snap(500, 40)
    west = straight.snap(100, 0)
    legs, cost, _ = straight.route(west[:2], branch[:2])
    assert cost == pytest.approx(200 + math.hypot(100, 20) + math.hypot(100, 20), abs=1.0)
    pts, _, _ = straight.geometry(legs)
    assert bt.cumulative(pts)[-1] == pytest.approx(cost, abs=0.01) and bt.uturns(pts) == 0
    assert straight.route(branch[:2], east[:2]) is None


def test_line_goes_there_and_back(straight):
    names = {"A": 60, "B": 200, "C": 540}
    by_name = {n: station(straight, n, x, 0) for n, x in names.items()}
    there, back, fold_t, fold_s = bt.build_line(dict(ref="X", stops=["A", "B", "C"]), straight, by_name)
    assert fold_t and fold_s
    for legs, order in ((there, "ABC"), (back, "CBA")):
        pts, _, _ = straight.geometry(legs)
        stops, length = bt.stops_on(straight, legs, by_name)
        assert length == pytest.approx(600.0, abs=0.1) and bt.uturns(pts) == 0
        assert "".join(s[1] for s in stops) == order


def test_unknown_stop_is_refused():
    with pytest.raises(RuntimeError, match="arret inconnu"):
        bt.candidates({}, "Nulle part", None)


def test_line_table():
    refs = [l["ref"] for l in bt.LINES]
    assert len(refs) == len(set(refs))
    for l in bt.LINES:
        assert len(l["termini"]) == 2 and len(l["stops"]) >= 2 and l["headway"] > 0
        assert len(l["color"]) == 7 and int(l["color"][1:], 16) >= 0


def test_runs_of():
    assert bt.runs_of(np.array([1, 1, 0, 0, 1], bool)) == [(0, 1), (4, 4)] and bt.runs_of(np.zeros(3, bool)) == []


def test_run_time_matches_a_simulated_tram():
    for gap in (20.0, 120.0, 800.0):
        s = v = t = 0.0
        dt = 0.001
        while s < gap - 1e-3 and t < 200.0:
            brake = v * v / (2.0 * bt.BRAKE) >= gap - s
            v = max(v - bt.BRAKE * dt, 0.001) if brake else min(v + bt.ACCEL * dt, bt.VMAX)
            s += v * dt
            t += dt
        assert bt.run_time(gap) == pytest.approx(t, abs=0.3)
