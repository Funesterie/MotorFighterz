"""build_grenoble_courses.py : chaque course et chaque boucle, sur des rues qui relient ses points de passage."""
import numpy as np
import pytest

import build_grenoble_courses as bc
from conftest import write_roads

EVERY = [(c, c["kind"] == "circuit") for c in bc.COURSES] + [(l, True) for l in bc.LOOPS]


def streets_through(spec, closed):
    """Une rue par point de passage, de son nom, du milieu du troncon d'avant au milieu du suivant."""
    via = [np.array(v[:2], float) for v in spec["via"]]
    names = [v[2] if len(v) > 2 else spec["streets"][-1] for v in spec["via"]]
    n = len(via)
    roads = []
    for k in range(n):
        before = [(via[k - 1] + via[k]) / 2] if closed or k > 0 else []
        after = [(via[k] + via[(k + 1) % n]) / 2] if closed or k < n - 1 else []
        roads.append(dict(points=[tuple(p) for p in before + [via[k]] + after], cls="primary", name=names[k]))
    return via, roads


@pytest.mark.parametrize("spec, closed", EVERY, ids=[s["id"] for s, _ in EVERY])
def test_route_passes_by_every_point(spec, closed, tmp_path, flat):
    via, roads = streets_through(spec, closed)
    write_roads(tmp_path, roads)
    pts, names, width = bc.Network(str(tmp_path), flat).route(spec["via"], set(spec["streets"]), closed)
    assert len(pts) == len(names) and width == 14.0
    for p in via:
        assert np.linalg.norm(pts[:, :2] - p, axis=1).min() < 0.5
    assert np.linalg.norm(np.diff(pts[:, :2], axis=0), axis=1).max() <= 6.01
    assert not closed or np.linalg.norm(pts[0] - pts[-1]) < 0.1
    assert not bc.uturn_points(pts)
    assert set(names) <= set(spec["streets"])


def test_specs_are_consistent():
    ids = [s["id"] for s, _ in EVERY]
    assert len(ids) == len(set(ids))
    for spec, _ in EVERY:
        assert len(spec["via"]) >= 2
        for v in spec["via"]:
            assert max(abs(v[0]), abs(v[1])) < bc.bg.CITY_HALF
            assert len(v) == 2 or v[2] in spec["streets"], f"{spec['id']} : {v[2]}"
    for c in bc.COURSES:
        assert c["kind"] in ("drag", "sprint", "circuit") and 0 < c["finish"] < c["reward"]


def grid_network(tmp_path, flat, classes=("primary", "primary")):
    """Deux rues de (0, 0) a (100, 0) : tout droit, ou un detour par le nord."""
    write_roads(tmp_path, [
        dict(points=[(-50, 0), (0, 0)], cls="primary", name="Debut"),
        dict(points=[(0, 0), (100, 0)], cls=classes[0], name="Droite"),
        dict(points=[(0, 0), (0, 30), (100, 30), (100, 0)], cls=classes[1], name="Detour"),
        dict(points=[(100, 0), (150, 0)], cls="primary", name="Fin")])
    return bc.Network(str(tmp_path), flat)


@pytest.mark.parametrize("classes, name", [(("primary", "primary"), "Droite"), (("service", "primary"), "Detour")])
def test_shortest_way_prefers_the_main_streets(tmp_path, flat, classes, name):
    net = grid_network(tmp_path, flat, classes)
    _, names, _ = net.route([(-40, 0), (140, 0)], set())
    assert name in names and len(set(names)) == 3


def test_remove_spurs_cuts_a_dead_end():
    pts = np.array([[0, 0, 0], [10, 0, 0], [20, 0, 0], [20, 5, 0], [20, 10, 0], [20, 5, 0], [20, 0, 0], [30, 0, 0]], float)
    out, names = bc.remove_spurs(pts, list("abcdefgh"), False)
    assert out[:, 0].tolist() == [0, 10, 20, 30] and not out[:, 1].any() and names == list("abch")


@pytest.mark.parametrize("length, kind, count", [(100.0, "sprint", 2), (100.0, "circuit", 3), (2600.0, "sprint", 10)])
def test_checkpoints_end_at_the_finish(length, kind, count):
    cum = np.linspace(0.0, length, 200)
    marks, streets = bc.checkpoints(cum, ["Rue"] * 200, kind)
    assert len(marks) == len(streets) == count and marks[-1] == length and marks == sorted(marks)
