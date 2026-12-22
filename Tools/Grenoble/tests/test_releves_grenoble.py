"""Tests hors ligne sur une rue inventee. Lancer depuis Tools/Grenoble : python -m unittest discover -s tests -v"""
import contextlib, csv, io, json, sys, tempfile, unittest, urllib.error
from pathlib import Path
from unittest import mock

import numpy as np
from shapely.geometry import LineString, box, mapping

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import build_grenoble as bg
import releves_grenoble as R

X, Y = round(bg.E0), round(bg.N0)
EMPRISE = (X - 50, Y - 50, X + 50, Y + 50)
SOL = 212.0


def rect(x0, y0, x1, y1):
    return box(X + x0, Y + y0, X + x1, Y + y1)


# Rue est-ouest de 8 m entre facades (y = -4 a 4). A et B sont mitoyens au nord, C est au sud, D dans la cour de A et B.
FORMES = {"A": rect(-20, 4, 0, 14), "B": rect(0, 4, 12, 14), "C": rect(-20, -14, 12, -4), "D": rect(-10, 20, -5, 25)}
HAUTEURS = {"A": 15.0, "B": 12.0, "C": 18.0, "D": 3.0}


def batiment(cle, g, **plus):
    p = {"cleabs": cle, "hauteur": HAUTEURS.get(cle, 10.0), "methode_d_acquisition_altimetrique": "Corrélation",
         "methode_d_acquisition_planimetrique": "BDParcellaire recalée", "precision_planimetrique": 3,
         "precision_altimetrique": 1, "nombre_d_etages": 4, "altitude_minimale_sol": 210.0, "altitude_maximale_sol": 210.5, **plus}
    return {"properties": p, "geometry": mapping(g)}


def route(cle="R1", acces="Libre", **plus):
    return {"properties": {"cleabs": cle, "nom_voie_ban_gauche": "Rue Hector Berlioz", "largeur_de_chaussee": 3,
                           "position_par_rapport_au_sol": "0", "acces_vehicule_leger": acces, "precision_planimetrique": 3, **plus},
            "geometry": mapping(LineString([(X - 18, Y), (X + 10, Y)]))}


def scene(highway="residential", bat=None, routes=None, trou=False):
    mnt = np.full((200, 200), SOL)
    mns = mnt.copy()
    xs = EMPRISE[0] + (np.arange(200) + .5) * .5
    ys = EMPRISE[3] - (np.arange(200) + .5) * .5
    for k, g in FORMES.items():
        a, b, c, d = g.bounds
        mns[np.ix_((ys > b) & (ys < d), (xs > a) & (xs < c))] += HAUTEURS[k]
    if trou:
        mnt[:] = mns[:] = -9999.0
    return {"meta": {"telecharge_le": "2026-01-01", "service_osm": "test"},
            "batiments": bat or [batiment(k, g) for k, g in FORMES.items()], "routes": routes or [route()],
            "mnt": R.Grille(mnt, EMPRISE), "mns": R.Grille(mns, EMPRISE),
            "osm_batiments": [("way/1", FORMES["A"], {"building": "yes", "name": "Maison A", "building:levels": "5"})],
            "osm_voies": [("way/2", LineString([(X - 30, Y + 1), (X + 30, Y + 1)]), {"highway": highway, "name": "Rue Hector-Berlioz"})]}


SECTEUR = {"titre": "Essai", "voies": ["Rue Hector-Berlioz"]}


def relever(**k):
    r = R.relever("essai", SECTEUR, scene(**k))
    return r, {b["id"]: b for b in r["batiments"]}


class Batiments(unittest.TestCase):
    def test_facades_mitoyennete_et_cour(self):
        r, b = relever()
        self.assertEqual(set(b), {"A", "B", "C"})                       # D n'a pas de facade sur la rue
        rue = [f for f in b["A"]["facades"] if f["voie"]]
        self.assertEqual([f["longueur"]["valeur"] for f in rue], [20.0])
        self.assertEqual(b["A"]["mur_mitoyen_m"], 10.0)
        self.assertEqual(sum(f["longueur"]["valeur"] for f in b["A"]["facades"]), 50.0)
        self.assertEqual(rue[0]["longueur"]["precision_m"], 3)          # la precision annoncee par l'IGN suit la valeur

    def test_hauteurs_lidar(self):
        _, b = relever()
        for k in "ABC":
            f = next(f for f in b[k]["facades"] if f["voie"])
            self.assertEqual((f["hauteur"]["valeur"], f["hauteur"]["statut"], f["hauteur"]["source"]), (HAUTEURS[k], "mesure", R.SRC_LIDAR))
            self.assertEqual(f["sol_pied"]["valeur"], SOL)
            self.assertFalse(f["a_verifier"])
            self.assertEqual(b[k]["a_verifier"], [])
        self.assertEqual(b["A"]["osm"]["etiquettes"]["name"], "Maison A")

    def test_sans_lidar_rien_n_est_presente_comme_mesure_a_tort(self):
        bat = [batiment(k, g, methode_d_acquisition_altimetrique="Interpolation bâti BDTopo") for k, g in FORMES.items()]
        _, b = relever(trou=True, bat=bat)
        self.assertEqual((b["A"]["hauteur_mediane"]["valeur"], b["A"]["hauteur_mediane"]["statut"]), (15.0, "estime"))
        self.assertEqual((b["A"]["sol"]["bas"]["source"], b["A"]["sol"]["bas"]["statut"]), (R.SRC_TOPO, "estime"))
        self.assertTrue(any("LiDAR" in a for a in b["A"]["a_verifier"]))
        self.assertIsNone(b["A"]["hauteur_haut"]["valeur"])
        self.assertTrue(all(f["a_verifier"] and f["sol_pied"]["statut"] == "inconnu" for f in b["A"]["facades"]))

    def test_sans_aucune_hauteur_la_regle_du_jeu_est_estimee(self):
        bat = [batiment(k, g, hauteur=None, precision_altimetrique=9999, methode_d_acquisition_altimetrique="Pas de Z")
               for k, g in FORMES.items()]
        h = relever(trou=True, bat=bat)[1]["A"]["hauteur_mediane"]
        self.assertEqual((h["statut"], h["source"], h["valeur"]), ("estime", R.SRC_JEU, 4 * 3.1 + 1))

    def test_batiment_absent_du_lidar_signale(self):
        d = scene()
        d["mns"] = d["mnt"]
        b = {x["id"]: x for x in R.relever("essai", SECTEUR, d)["batiments"]}
        self.assertIn("ne voit presque pas de volume", " ".join(b["A"]["a_verifier"]))
        self.assertTrue(all(f["a_verifier"] for f in b["A"]["facades"]))

    def test_desaccord_entre_sources_signale(self):
        bat = [batiment(k, g, hauteur=40.0) for k, g in FORMES.items()]
        self.assertIn("hors de la plage LiDAR", relever(bat=bat)[1]["A"]["a_verifier"][0])

    def test_facade_sans_voie_visible(self):
        # Un ecran bati entre la rue et le batiment : pas de facade attribuee a la rue.
        ecran = {"A": rect(-20, 4, 12, 8), "B": rect(-20, 12, 12, 20)}
        _, b = relever(bat=[batiment(k, g) for k, g in ecran.items()])
        self.assertEqual(set(b), {"A"})

    def test_pan_legerement_courbe_reste_une_facade(self):
        pans = [("r", (0, 0), (10, 0)), ("r", (10, 0), (20, 1)), ("r", (20, 1), (20, 9))]
        self.assertEqual([len(p) for _, p in R.regrouper(pans)], [3, 2])

    def test_depart_du_contour_au_milieu_d_une_facade(self):
        pans = [("r", (5, 0), (10, 0)), ("r", (10, 0), (10, 9)), (None, (10, 9), (0, 9)), (None, (0, 9), (0, 0)), ("r", (0, 0), (5, 0))]
        s = R.regrouper(pans)
        self.assertEqual((len(s), R.longueur(s[0][1])), (4, 10.0))


class Rues(unittest.TestCase):
    def test_largeur_et_altitude(self):
        s = relever()[0]["rues"][0]
        self.assertEqual((s["entre_facades_min"]["valeur"], s["entre_facades_mediane"]["valeur"]), (8.0, 8.0))
        self.assertEqual(s["chaussee"]["statut"], "estime")
        self.assertTrue(all(q["altitude_m"] == SOL for q in s["profil"]["points"]))

    def test_cote_ouvert_largeur_inconnue(self):
        s = relever(bat=[batiment("A", FORMES["A"])])[0]["rues"][0]
        self.assertEqual((s["entre_facades_min"]["valeur"], s["entre_facades_min"]["statut"]), (None, "inconnu"))

    def test_pont_sans_altitude(self):
        s = relever(routes=[route(position_par_rapport_au_sol="1")])[0]["rues"][0]
        self.assertTrue(all(q["altitude_m"] is None for q in s["profil"]["points"]))

    def test_acces_jamais_ouvert_sur_une_seule_source(self):
        v = lambda **k: relever(**k)[0]["rues"][0]["acces_moto"]["verdict"]
        self.assertEqual(v(), "ouvert selon IGN et OSM")
        self.assertEqual(v(highway="pedestrian"), "incertain")
        self.assertEqual(v(routes=[route(acces="Restreint aux ayants droit")]), "incertain")
        self.assertEqual(v(routes=[route(reserve_aux_bus="Sens direct")]), "incertain")
        self.assertEqual(v(highway="pedestrian", routes=[route(acces="Restreint aux ayants droit")]), "non ouvert selon IGN et OSM")
        d = scene()
        d["osm_voies"] = []
        self.assertEqual(R.relever("essai", SECTEUR, d)["rues"][0]["acces_moto"]["verdict"], "incertain")

    def test_etiquettes_osm(self):
        for t, attendu in (({"highway": "residential", "motorcycle": "no"}, False), ({"highway": "service"}, None),
                           ({"highway": "residential", "access": "private"}, False), ({"highway": "pedestrian", "access": "yes"}, False),
                           ({"highway": "pedestrian", "motor_vehicle": "yes"}, True), ({"highway": "residential", "motor_vehicle": "delivery"}, False)):
            self.assertIs(R.acces_osm(t), attendu, t)

    def test_voie_absente_refusee(self):
        with self.assertRaisesRegex(ValueError, "introuvables"):
            R.relever("essai", {**SECTEUR, "voies": ["Rue Inventee"]}, scene())


class Entrees(unittest.TestCase):
    def test_grille_nord_en_haut_et_trous(self):
        g = R.Grille(np.array([[1.0, 2.0], [3.0, -9999.0]]), (0, 0, 1, 1))
        self.assertEqual(list(g.dans(box(0, .5, .5, 1))), [1.0])
        self.assertEqual(len(g.dans(box(.5, 0, 1, .5))), 0)
        self.assertIsNone(g.en(.5, .5))
        self.assertIsNone(g.en(9, 9))

    def test_osm_relation_avec_cour(self):
        lon, lat = bg.WGS.transform([X, X + 20, X + 20, X, X + 5, X + 10, X + 10, X + 5], [Y, Y, Y + 20, Y + 20, Y + 5, Y + 5, Y + 10, Y + 10])
        n = "".join(f'<node id="{i}" lon="{o}" lat="{a}"/>' for i, (o, a) in enumerate(zip(lon, lat)))
        w = lambda i, r: f'<way id="{i}">' + "".join(f'<nd ref="{k}"/>' for k in r) + "</way>"
        xml = (f'<osm>{n}{w(1, [0, 1, 2])}{w(2, [2, 3, 0])}{w(3, [4, 5, 6, 7, 4])}<relation id="9"><member type="way" ref="1" role="outer"/>'
               '<member type="way" ref="2" role="outer"/><member type="way" ref="3" role="inner"/><tag k="building" v="yes"/></relation></osm>')
        (ident, g, _), = R.lire_osm(xml.encode())[0]
        self.assertEqual((ident, round(g.area)), ("relation/9", 375))

    def test_wfs_pagine_et_refuse_une_reponse_tronquee(self):
        page = lambda n, total: json.dumps({"features": [{}] * n, "numberMatched": total}).encode()
        with mock.patch.object(R, "telecharger", side_effect=[page(1000, 1500), page(500, 1500)]):
            self.assertEqual(len(R.telecharger_wfs("c", EMPRISE)), 1500)
        with mock.patch.object(R, "telecharger", side_effect=[page(1000, 1500), page(0, 1500)]):
            self.assertRaises(RuntimeError, R.telecharger_wfs, "c", EMPRISE)

    def test_osm_repli(self):
        with mock.patch.object(R, "telecharger", side_effect=[urllib.error.URLError("plein"), b"<osm/>"]), contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(R.telecharger_osm([5, 45, 6, 46]), (R.OSM_API, b"<osm/>"))

    def test_hors_ligne_sans_cache(self):
        with tempfile.TemporaryDirectory() as t, mock.patch.object(R, "telecharger", side_effect=AssertionError("reseau")):
            self.assertRaises(FileNotFoundError, R.charger, {"emprise_lonlat": [5, 45, 6, 46]}, t, True)

    def test_fichiers(self):
        with tempfile.TemporaryDirectory() as t:
            R.ecrire(relever()[0], t)
            r = json.loads((Path(t) / "releve.json").read_text("utf-8"))
            self.assertEqual(r["repere"]["echelle"], "1:1")
            with (Path(t) / "facades.csv").open(encoding="utf-8-sig", newline="") as f:
                lignes = list(csv.DictReader(f, delimiter=";"))
            self.assertEqual(len(lignes), sum(len(b["facades"]) for b in r["batiments"]))
            self.assertTrue(all(l[k] for l in lignes for k in ("longueur_statut", "longueur_source", "hauteur_statut", "hauteur_source")))
            self.assertIn("Rue Hector-Berlioz", (Path(t) / "README.md").read_text("utf-8"))
            self.assertTrue((Path(t) / "plan.svg").read_text("utf-8").rstrip().endswith("</svg>"))


if __name__ == "__main__":
    unittest.main()
