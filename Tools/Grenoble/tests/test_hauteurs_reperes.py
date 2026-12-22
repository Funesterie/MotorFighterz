"""Hauteurs mesurees des reperes : elles passent avant les donnees Overture, et ne touchent aucun autre batiment."""
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import build_grenoble as bg     # noqa: E402

VERCORS = "ecbd7cb0-5c70-4567-9ef1-cdd0cd9e3a68"


def test_measured_height_wins_over_map_data():
    assert bg.building_height(None, 15, "apartments", 1378.0, 906.0, 609.0, VERCORS) == 92.1
    assert bg.building_height(60.0, None, None, 467.0, 498.0, -3014.0, "701fe699-fbf1-4acb-a71c-ed2e168025b0") == 46.0


def test_other_buildings_keep_the_usual_formula():
    assert bg.building_height(None, 15, "apartments", 1378.0, 906.0, 609.0, "autre") == pytest.approx(47.5)
    assert bg.building_height(60.0, None, None, 467.0, 498.0, -3014.0, "autre") == 60.0
