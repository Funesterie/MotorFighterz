"""build_grenoble_marquages.py : les bandes peintes et le fichier .mfrm."""
import numpy as np
import pytest

import build_grenoble as bg
import build_grenoble_marquages as bm
from conftest import GRID
from formats import read_paint


@pytest.fixture(scope="module")
def paint(city, tmp_path_factory):
    out = tmp_path_factory.mktemp("marquages") / "grenoble_marquages.mfrm"
    with pytest.MonkeyPatch.context() as mp:
        mp.setattr(bg, "Z0", 0.0)
        bm.build(city, out)
    return read_paint(out)


def test_paint_is_on_the_axis_and_out_of_the_junctions(paint):
    p = np.concatenate([v for v, _ in paint.tiles.values()]) / 100.0
    x, north = p[:, 0], -p[:, 1]
    assert paint.dashes > 50 and paint.solid > 0
    # Seules les avenues nord-sud ont un axe peint, large de 17 cm.
    assert np.min(np.abs(x[:, None] - np.array(GRID)), axis=1).max() == pytest.approx(0.085, abs=0.01)
    # Rien au milieu des carrefours (rue de 8 m, donc 4 m de part et d'autre, plus un degagement).
    assert np.min(np.abs(north[:, None] - np.array(GRID)), axis=1).min() > 4.0


def test_paint_faces_up(paint):
    for p, t in paint.tiles.values():
        a, b, c = (p[t[:, k]] for k in range(3))
        assert (np.cross(b - a, c - a)[:, 2] < 0).all()        # Unreal : face visible, produit vectoriel oppose


def test_merge_intervals():
    assert bm.merge_intervals([(5, 6), (0, 2), (1, 3), (4, 4), (3, 3.5)]) == [(0, 3.5), (5, 6)]


def test_clip_diagonal_splits_without_loss():
    def area(poly):
        x, y = np.array(poly).T
        return abs(np.dot(x, np.roll(y, -1)) - np.dot(y, np.roll(x, -1))) / 2.0
    rect = [(0.4, 0.1), (0.6, 0.1), (0.6, 0.9), (0.4, 0.9)]
    parts = [bm.clip_diagonal(rect, s) for s in (-1, 1)]
    assert sum(area(p) for p in parts) == pytest.approx(0.16)
    assert all(v >= u - 1e-9 for u, v in parts[1]) and all(v <= u + 1e-9 for u, v in parts[0])
