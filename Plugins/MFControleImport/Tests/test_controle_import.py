"""Tests hors Unreal, avec un faux module unreal limité aux appels de lecture prévus.

    python Plugins/MFControleImport/Tests/test_controle_import.py

Le faux module suit la documentation d'Epic. Il ne prouve pas que ces appels existent à l'identique dans la 5.9.
"""
import json
import math
import os
import sys
import tempfile
import types
import unittest

PYTHON = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "Content", "Python")
sys.path.insert(0, PYTHON)

from mf_controle_import import analyse  # noqa: E402
from mf_controle_import.kit import controle_temoin as ct  # noqa: E402


class Vector:
    def __init__(self, x, y, z):
        self.x, self.y, self.z = x, y, z


class Objet:
    """Objet sans attribut implicite : tout appel non prévu lève AttributeError."""

    def __init__(self, **champs):
        self.__dict__.update(champs)


class Donnees(Objet):
    pass


class StaticMesh(Objet):
    pass


class Actor(Objet):
    pass


class StaticMeshActor(Actor):
    pass


class Scene:
    """Témoin posé dans un niveau, avec les défauts demandés."""

    def __init__(self, conversion=ct.conv, normale=ct.nconv, position=(0, 0, 0), echelle=(1, 1, 1), convexes=4,
                 nanite=False, acteurs=1, traces=None, intrus=False, salit=False, ordre_impact=None):
        self.dossier = tempfile.mkdtemp()
        self.sali = False
        m = ct.simuler(conversion, normale)
        traces = traces or m["traces"]

        def proprietes(**valeurs):
            return Objet(get_editor_property=lambda nom: valeurs[nom])

        self.mesh = StaticMesh(get_num_sections=lambda lod: 1,
                               get_editor_property=lambda nom: {"asset_import_data": Donnees()}[nom])
        rotation = Objet(roll=0.0, pitch=0.0, yaw=0.0)
        transformation = Objet(translation=Vector(*position), scale3d=Vector(*echelle),
                               rotation=Objet(rotator=lambda: rotation))
        composant = Objet(static_mesh=self.mesh, get_world_transform=lambda: transformation)
        temoins = [StaticMeshActor(static_mesh_component=composant, get_name=lambda: "Temoin")
                   for _ in range(acteurs)]
        voisin = Actor(get_name=lambda: "Voisin")

        def charger(chemin):
            self.sali = salit
            return self.mesh

        def section(mesh, lod, index):
            vecteurs = lambda cle: [Vector(*v) for v in m[cle]]
            return vecteurs("vertices"), m["triangles"], vecteurs("normals"), [], []

        def tracer(monde, depart, arrivee, canal, complexe, ignores, dessin, soi):
            debut = [depart.x - position[0], depart.y - position[1], depart.z - position[2]]
            nom = next((n for n, t in ct.TRACES.items() if math.dist(t[0], debut) < 0.1), None)
            impact = nom and traces["complexe" if complexe else "simple"][nom]
            if not impact:
                return None
            point = Vector(*[a + b for a, b in zip(impact["point"], position)])
            champs = [True, False, 0.5, 100.0, point, point, Vector(*impact["normal"]), Vector(*impact["normal"]),
                      None, voisin if intrus else temoins[0]]
            if ordre_impact:
                champs = [champs[i] for i in ordre_impact]
            return Objet(to_tuple=lambda: tuple(champs))

        sous_systemes = {
            "mesh": Objet(get_nanite_settings=lambda x: proprietes(enabled=nanite),
                          get_lod_build_settings=lambda x, lod: proprietes(build_scale3d=Vector(1, 1, 1)),
                          get_convex_collision_count=lambda x: convexes),
            "acteurs": Objet(get_all_level_actors=lambda: temoins + [voisin]),
            "editeur": Objet(get_editor_world=lambda: "monde")}
        self.dialogues = []
        self.unreal = types.ModuleType("unreal")
        self.unreal.__dict__.update(
            Vector=Vector, StaticMesh=StaticMesh, Actor=Actor, StaticMeshActor=StaticMeshActor,
            StaticMeshEditorSubsystem="mesh", EditorActorSubsystem="acteurs", UnrealEditorSubsystem="editeur",
            get_editor_subsystem=sous_systemes.__getitem__, load_asset=charger,
            ProceduralMeshLibrary=Objet(get_section_from_static_mesh=section),
            SystemLibrary=Objet(get_engine_version=lambda: "5.9 simulé", line_trace_single=tracer),
            TraceTypeQuery=Objet(TRACE_TYPE_QUERY1=1), DrawDebugTrace=Objet(NONE=0),
            EditorLoadingAndSavingUtils=Objet(
                get_dirty_map_packages=lambda: [],
                get_dirty_content_packages=lambda: [Objet(get_name=lambda: "/Game/Sali")] if self.sali else []),
            Paths=Objet(project_saved_dir=lambda: self.dossier, convert_relative_path_to_full=lambda c: c),
            EditorDialog=Objet(show_message=lambda *a: self.dialogues.append(a)), AppMsgType=Objet(OK=0),
            log=lambda texte: None, log_warning=lambda texte: None)

    def lancer(self, phase="import", **options):
        sys.modules["unreal"] = self.unreal
        sys.modules.pop("mf_controle_import.mesure", None)
        import mf_controle_import
        mf_controle_import.__dict__.pop("mesure", None)
        verdict = mf_controle_import.lancer(phase, **options)
        with open(os.path.join(self.dossier, "ControleImport", phase + ".resultat.json"), encoding="utf-8") as flux:
            self.resultat = json.load(flux)
        with open(os.path.join(self.dossier, "ControleImport", phase + ".md"), encoding="utf-8") as flux:
            self.rapport = flux.read()
        return verdict

    def echecs(self):
        return {l["nom"]: l["detail"] for l in self.resultat["lignes"] if not l["ok"]}

    def rubriques_en_echec(self):
        return {l["rubrique"] for l in self.resultat["lignes"] if l["ok"] is False}


def decaler(delta):
    return lambda p: [a + b for a, b in zip(ct.conv(p), delta)]


DECALAGE = analyse.decalage_cm("decalage")


class Phases(unittest.TestCase):
    def test_temoin_conforme(self):
        s = Scene()
        self.assertEqual(s.lancer(), "CONFORME", s.rapport if hasattr(s, "rapport") else "")
        self.assertEqual({l["rubrique"] for l in s.resultat["lignes"]}, set(analyse.RUBRIQUES))
        self.assertEqual(s.dialogues, [])

    def test_dialogue_seulement_sur_demande(self):
        s = Scene()
        s.lancer(dialogue=True)
        self.assertEqual(len(s.dialogues), 1)

    def test_miroir(self):
        s = Scene(lambda p: [100 * x for x in p], lambda n: n)
        self.assertEqual(s.lancer(), "NON CONFORME")
        self.assertIn("Miroir", s.rubriques_en_echec())
        self.assertIn("miroir", s.echecs()["Sommets, axes et échelle"])

    def test_miroir_par_echelle_negative_de_l_acteur(self):
        s = Scene(echelle=(1, -1, 1))
        self.assertEqual(s.lancer(), "NON CONFORME")
        self.assertIn("Orientation avec l'échelle de l'acteur", s.echecs())
        self.assertNotIn("Orientation du maillage", s.echecs())

    def test_erreur_masquee_par_l_acteur(self):
        s = Scene(lambda p: [x / 100 for x in ct.conv(p)], echelle=(100, 100, 100))
        self.assertEqual(s.lancer(), "NON CONFORME")
        self.assertIn("masquée", s.echecs()["Facteur total maillage × acteur"])

    def test_normales(self):
        s = Scene(normale=lambda n: n)
        self.assertEqual(s.lancer(), "NON CONFORME")
        self.assertEqual(s.rubriques_en_echec(), {"Normales"})

    def test_collisions(self):
        s = Scene(convexes=1)
        self.assertEqual(s.lancer(), "NON CONFORME")
        self.assertEqual(s.rubriques_en_echec(), {"Collisions"})

    def test_geometrie_inconnue_jamais_conforme(self):
        s = Scene(lambda p: [ct.conv(p)[0] * 1.5, *ct.conv(p)[1:]])
        self.assertEqual(s.lancer(), "NON CONFORME")
        self.assertIn("Orientation du maillage", s.echecs())

    def test_controles_negatifs(self):
        x100 = lambda p: [100 * x for x in ct.conv(p)]
        tourne = lambda p: [ct.conv(p)[1], -ct.conv(p)[0], ct.conv(p)[2]]
        for phase, conversion, attendu in (("neg_echelle", x100, "CONTRÔLE NÉGATIF RÉUSSI"),
                                           ("neg_axe", tourne, "CONTRÔLE NÉGATIF RÉUSSI"),
                                           ("neg_echelle", tourne, "CONTRÔLE NÉGATIF RATÉ"),
                                           ("neg_axe", x100, "CONTRÔLE NÉGATIF RATÉ"),
                                           ("neg_echelle", ct.conv, "CONTRÔLE NÉGATIF RATÉ"),
                                           ("neg_axe", ct.conv, "CONTRÔLE NÉGATIF RATÉ")):
            with self.subTest(phase=phase, attendu=attendu):
                self.assertEqual(Scene(conversion).lancer(phase), attendu)

    def test_decalage(self):
        s = Scene(position=DECALAGE)
        self.assertEqual(s.lancer("decalage"), "CONFORME", s.echecs() if hasattr(s, "resultat") else "")
        ancre = next(l for l in s.resultat["lignes"] if l["nom"] == "Ancre A dans le monde")
        self.assertIn("(20000.000 ; -30500.000 ; 1214.000)", ancre["detail"])

    def test_decalage_tolerance_du_protocole(self):
        for ecart, attendu in ((0.005, "CONFORME"), (0.05, "NON CONFORME")):
            position = [DECALAGE[0] + ecart, *DECALAGE[1:]]
            self.assertEqual(Scene(position=position).lancer("decalage"), attendu)

    def test_decalage_compte_deux_fois(self):
        s = Scene(decaler(DECALAGE), position=DECALAGE)
        self.assertEqual(s.lancer("decalage"), "NON CONFORME")
        self.assertIn("dans les sommets et dans l'acteur", s.echecs()["Origine du maillage"])
        self.assertIn("(40000.000 ; -60500.000 ; 2414.000)", s.echecs()["Ancre A dans le monde"])

    def test_acteur_oublie_a_l_origine(self):
        self.assertEqual(Scene().lancer("decalage"), "NON CONFORME")


class Conditions(unittest.TestCase):
    def test_mesure_impossible(self):
        for options, extrait in (({"acteurs": 0}, "trouvé : 0"), ({"acteurs": 2}, "trouvé : 2"),
                                 ({"nanite": True}, "Nanite")):
            with self.subTest(options):
                s = Scene(**options)
                self.assertEqual(s.lancer(), "MESURE IMPOSSIBLE")
                self.assertIn(extrait, s.rapport)

    def test_ordre_des_champs_d_impact_inattendu(self):
        s = Scene(ordre_impact=[0, 1, 2, 3, 6, 7, 4, 5, 8, 9])
        self.assertEqual(s.lancer(), "MESURE IMPOSSIBLE")
        self.assertIn("to_tuple", s.rapport)

    def test_objet_voisin_sur_un_trace(self):
        s = Scene(intrus=True)
        self.assertEqual(s.lancer(), "NON CONFORME")
        self.assertEqual(s.echecs(), {"Aucun autre objet sur les tracés": "Voisin"})

    def test_paquet_modifie_signale(self):
        s = Scene(salit=True)
        self.assertEqual(s.lancer(), "NON CONFORME")
        self.assertIn("/Game/Sali", s.rapport)

    def test_echec_remplace_l_ancien_succes(self):
        bon, mauvais = Scene(), Scene(acteurs=0)
        mauvais.dossier = bon.dossier
        mauvais.unreal.Paths = bon.unreal.Paths
        self.assertEqual(bon.lancer(), "CONFORME")
        mauvais.lancer()
        self.assertEqual(mauvais.resultat["verdict"], "MESURE IMPOSSIBLE")


class Bilan(unittest.TestCase):
    def resultats(self):
        verdicts = {"neg_echelle": analyse.NEGATIF_REUSSI, "neg_axe": analyse.NEGATIF_REUSSI}
        return {phase: {"verdict": verdicts.get(phase, analyse.CONFORME), "moteur": "5.9", "importeur": "X",
                        "date": "2026-12-22T18:0%d:00+01:00" % i} for i, phase in enumerate(analyse.PHASES)}

    def test_complet(self):
        self.assertEqual(analyse.bilan(self.resultats())["verdict"], analyse.BILAN_OK)

    def test_refus(self):
        def absent(r): del r["neg_axe"]
        def rate(r): r["neg_echelle"]["verdict"] = analyse.NEGATIF_RATE
        def ancien(r): r["import"]["date"] = "2026-12-22T19:00:00+01:00"
        def autre_moteur(r): r["reimport"]["moteur"] = "5.8"
        def importeur_inconnu(r):
            for x in r.values():
                x["importeur"] = "non relevé"
        for defaut in (absent, rate, ancien, autre_moteur, importeur_inconnu, dict.clear):
            with self.subTest(defaut.__name__):
                r = self.resultats()
                defaut(r)
                self.assertEqual(analyse.bilan(r)["verdict"], analyse.BILAN_KO)


class Kit(unittest.TestCase):
    def test_autotest(self):
        reussi, texte = analyse.autotest()
        self.assertTrue(reussi, texte)

    def test_reference_a_jour(self):
        self.assertEqual(analyse.REFERENCE, json.loads(json.dumps(ct.reference())))


class Menu(unittest.TestCase):
    def test_commandes_du_menu(self):
        entrees, sous_menu = [], Objet(add_menu_entry=lambda section, e: entrees.append(e))

        class Entree:
            def __init__(self, name, type):
                self.nom = name

            def set_label(self, titre):
                self.titre = titre

            def set_string_command(self, genre, personnalise, commande):
                self.commande = commande

        s = Scene()
        s.unreal.ToolMenus = Objet(get=lambda: Objet(
            extend_menu=lambda nom: Objet(add_sub_menu=lambda *a: sous_menu), refresh_all_widgets=lambda: None))
        s.unreal.ToolMenuEntry = Entree
        s.unreal.MultiBlockType = Objet(MENU_ENTRY=0)
        s.unreal.ToolMenuStringCommandType = Objet(PYTHON=0)
        sys.modules["unreal"] = s.unreal
        with open(os.path.join(PYTHON, "init_unreal.py"), encoding="utf-8") as flux:
            exec(compile(flux.read(), "init_unreal.py", "exec"), {"__name__": "init_unreal"})
        self.assertEqual(len(entrees), len(analyse.PHASES) + 1)
        for entree in entrees:
            exec(entree.commande, {})
        self.assertEqual(len(s.dialogues), len(entrees))


if __name__ == "__main__":
    unittest.main()
