"""build_grenoble_bus.py : lecture du GTFS, arrets le long du trajet, recalage sur les rues."""
import datetime
import zipfile

import numpy as np
import pytest

import build_grenoble as bg
import build_grenoble_bus as bb
import build_grenoble_courses as bc
from conftest import write_roads

DAY = datetime.date(2026, 6, 2)


def make_gtfs(tmp_path, last_time="17:10:00"):
    lonlat = lambda x: bg.WGS.transform(bg.E0 + x, bg.N0)
    files = {
        "routes.txt": "route_id,route_short_name,route_type,network_id\nR1,C1,3,CHRONO\nR2,A,0,TRAM\n",
        "stops.txt": "stop_id,stop_name,stop_lat,stop_lon\n" + "".join(
            f'S{k},"Grenoble, Arrêt {k}",{lonlat(x)[1]},{lonlat(x)[0]}\n' for k, x in enumerate((0, 300, 600))),
        "calendar.txt": "service_id,monday,tuesday,wednesday,thursday,friday,saturday,sunday,start_date,end_date\n"
                        "SEM,1,1,1,1,1,0,0,20260101,20261231\nETE,1,1,1,1,1,0,0,20260701,20260831\n"
                        "OTE,1,1,1,1,1,0,0,20260101,20261231\n",
        "calendar_dates.txt": "service_id,date,exception_type\nOTE,20260602,2\nPLUS,20260602,1\n",
        "trips.txt": "route_id,service_id,trip_id,trip_headsign,direction_id,shape_id\n"
                     "R1,SEM,T1,Est,0,H\nR1,PLUS,T2,Est,0,H\nR1,ETE,T3,Est,0,H\nR1,OTE,T4,Est,0,H\nR2,SEM,T5,Est,0,H\n",
        "stop_times.txt": "trip_id,arrival_time,departure_time,stop_id,stop_sequence\n" + "".join(
            f"{t},,17:0{5 * (k != 0)}:00,S{k},{k + 1}\n" for t in ("T1", "T2", "T3", "T4", "T5") for k in (1, 0))
            + "".join(f"{t},{last_time},,S2,3\n" for t in ("T1", "T2")),
        "shapes.txt": "shape_id,shape_pt_sequence,shape_pt_lat,shape_pt_lon\n" + "".join(
            f"H,{k},{lonlat(x)[1]},{lonlat(x)[0]}\n" for k, x in ((2, 600), (1, 0))),
    }
    path = tmp_path / "gtfs.zip"
    with zipfile.ZipFile(path, "w") as z:
        for name, text in files.items():
            z.writestr(name, "\ufeff" + text)
    return bb.Gtfs(path, DAY)


def test_gtfs_keeps_the_service_of_the_day(tmp_path):
    g = make_gtfs(tmp_path)
    assert sorted(g.trips) == ["T1", "T2"]
    (shape, stops), count = g.patterns[("R1", "0")].most_common(1)[0]
    assert (shape, stops, count) == ("H", ("S0", "S1", "S2"), 2)
    assert g.headway("R1") == 4 * 3600 / 2
    assert g.shapes["H"][:, 0] == pytest.approx([0.0, 600.0], abs=0.01)
    assert bb.choose_patterns(g, "R1") == [("H", ("S0", "S1", "S2"))]


def test_gtfs_times_after_midnight():
    assert bb.seconds("25:10:05") == 25 * 3600 + 605


def test_stop_label():
    assert bb.stop_label("Saint-Martin-d'Hères, Neyrpic, Est") == "Neyrpic, Est" and bb.stop_label(" Gare ") == "Gare"


def test_stops_stay_in_order_when_the_line_comes_back():
    out = np.c_[np.arange(0.0, 301.0, 3.0), np.zeros(101)]
    path = np.vstack([out, out[::-1] + [0.0, 4.0]])
    ks, ds = bb.place_stops(path, np.array([[30.0, 0.0], [270.0, 0.0], [240.0, 4.0], [30.0, 4.0]]))
    assert (np.diff(ks) > 0).all() and ds.max() < 0.01 and ks[1] < 101 < ks[2]


def test_merge_halts_keeps_the_longest_wait():
    halts = [(1.0, 240.0, "Terminus", False, 0.0), (500.0, 15.0, "Milieu", False, 1.0), (996.0, 15.0, "Terminus", True, 2.0)]
    assert bb.merge_halts(halts, 1000.0) == [[1.0, 240.0, "Terminus", 2.0], [500.0, 15.0, "Milieu", 1.0]]


def test_simplify_stays_within_tolerance():
    x = np.arange(0.0, 200.0, 3.0)
    pts = np.c_[x, 10.0 * np.sin(x / 30.0), np.zeros(len(x))]
    keep = bb.simplify(pts, np.full(len(x), 0.12))
    assert keep[0] == 0 and keep[-1] == len(x) - 1 and len(keep) < len(x)
    assert np.abs(np.interp(x, x[keep], pts[keep, 1]) - pts[:, 1]).max() < 0.15


def test_resample_keeps_corners():
    out = bb.resample(np.array([[0.0, 0.0], [10.0, 0.0], [10.0, 7.0]]), 3.0)
    assert np.linalg.norm(np.diff(out, axis=0), axis=1).max() <= 3.0 and [10.0, 0.0] in out.tolist()


def test_trace_is_moved_onto_the_street(tmp_path, flat):
    write_roads(tmp_path, [dict(points=[(-50, 0), (300, 0), (650, 0)], cls="primary", name="Cours")])
    matcher = bb.Matcher(bc.Network(str(tmp_path), flat), flat)
    dense = np.c_[np.arange(0.0, 601.0, 3.0), np.full(201, 5.0)]     # trace GTFS a 5 m de l'axe
    pts, onmap = matcher.match(dense)
    assert onmap.mean() > 0.95
    assert np.abs(pts[onmap][:, 1]).max() < 0.01
    assert pts[onmap][:, 2] == pytest.approx(210.0 + bg.ROAD_LIFT["primary"])
    assert (np.diff(pts[:, 0]) > 0).all()
