"""Tests sur scènes synthétiques. Lancer avec Blender ou avec le module bpy :

  blender --background --factory-startup --python tests/test_controle.py
  python tests/test_controle.py
"""
import ast
import hashlib
import json
import math
import os
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
RACINE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, RACINE)

import bpy  # noqa: E402
import numpy as np  # noqa: E402

import lancer_controle  # noqa: E402
from controle_echelle import analyse, cotes, rapport  # noqa: E402

CUBE_F = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)]


def boite_v(x, y, z, dx, dy, dz):
    return [(x + a * dx, y + b * dy, z + c * dz) for c in (0, 1) for a, b in ((0, 0), (1, 0), (1, 1), (0, 1))]


def objet(nom, verts, faces):
    me = bpy.data.meshes.new(nom)
    me.from_pydata(verts, [], faces)
    me.update()
    ob = bpy.data.objects.new(nom, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def boite(nom, x=0, y=0, z=0, dx=10, dy=10, dz=10, faces=CUBE_F):
    return objet(nom, boite_v(x, y, z, dx, dy, dz), faces)


def retourner(faces):
    return [f[::-1] for f in faces]


def plan(nom="Sol", t=100, z=0, faces=((0, 1, 2, 3),)):
    return objet(nom, [(-t, -t, z), (t, -t, z), (t, t, z), (-t, t, z)], faces)


def config(sol=("Sol",), liste=(), ignorer=(), **reglages):
    return cotes.valider({"version": 1, "reglages": reglages, "sol": {"objets": list(sol), "ignorer": list(ignorer)},
                          "cotes": list(liste)})


def cote(type_, valeur, *objets, tolerance=0.01, **autres):
    return {"id": f"{type_}-{valeur}", "type": type_, "valeur": valeur, "tolerance": tolerance,
            "objets": list(objets), **autres}


def controler(*a, **k):
    bpy.context.view_layer.update()
    return analyse.controler(bpy.context, config(*a, **k))


def constats(r, controle, objet=None):
    return [c for c in r["constats"] if c["controle"] == controle and (objet is None or c["objet"] == objet)]


def etat_scene():
    """Empreinte de toutes les propriétés simples de tous les blocs de données, plus les sommets."""
    h = hashlib.sha256()
    for prop in sorted(p.identifier for p in bpy.data.bl_rna.properties if p.type == "COLLECTION"):
        for bloc in getattr(bpy.data, prop):
            h.update(f"{prop}/{bloc.name}/{sorted(bloc.keys())}".encode())
            for p in bloc.bl_rna.properties:
                if p.type in {"BOOLEAN", "INT", "FLOAT", "STRING", "ENUM"}:
                    v = getattr(bloc, p.identifier)
                    h.update(f"{p.identifier}={v if isinstance(v, (str, int, float, set)) else [str(x) for x in v]}"
                             .encode())
    for me in bpy.data.meshes:
        a = np.empty(len(me.vertices) * 3, np.float32)
        me.vertices.foreach_get("co", a)
        h.update(a.tobytes())
        b = np.empty(len(me.loops), np.int32)
        me.loops.foreach_get("vertex_index", b)
        h.update(b.tobytes())
    for ob in bpy.data.objects:
        h.update(str((ob.name, ob.select_get(), ob.hide_get(), [m.name for m in ob.modifiers])).encode())
    for sc in bpy.data.scenes:
        u = sc.unit_settings
        h.update(str((u.system, u.scale_length, u.length_unit, sc.frame_current)).encode())
    return h.hexdigest()


class Base(unittest.TestCase):
    def setUp(self):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        bpy.context.scene.unit_settings.system = "METRIC"
        bpy.context.scene.unit_settings.scale_length = 1.0


class Unites(Base):
    def test_conforme(self):
        self.assertEqual(controler()["controles"]["unites"], "conforme")

    def test_centimetres(self):
        bpy.context.scene.unit_settings.scale_length = 0.01
        self.assertEqual(constats(controler(), "unites")[0]["gravite"], "erreur")

    def test_imperial_et_autre_scene(self):
        bpy.context.scene.unit_settings.system = "IMPERIAL"
        bpy.data.scenes.new("Autre").unit_settings.scale_length = 0.5
        r = controler()
        self.assertEqual({c["objet"] for c in constats(r, "unites")}, {"Scene", "Autre"})
        self.assertEqual({c["gravite"] for c in constats(r, "unites")}, {"avertissement"})


class Echelles(Base):
    def test_natures(self):
        boite("Bon")
        for nom, e in (("Uni", (2, 2, 2)), ("Non", (1, 1, 1.1)), ("Mir", (-1, 1, 1)), ("Nul", (1, 1, 0))):
            boite(nom).scale = e
        r = controler()
        self.assertEqual(constats(r, "echelles", "Bon"), [])
        self.assertIn(", uniforme", constats(r, "echelles", "Uni")[0]["message"])
        self.assertIn("non uniforme", constats(r, "echelles", "Non")[0]["message"])
        self.assertIn("miroir", constats(r, "echelles", "Mir")[0]["message"])
        self.assertEqual(constats(r, "echelles", "Nul")[0]["gravite"], "erreur")

    def test_parent(self):
        vide = bpy.data.objects.new("Parent", None)
        bpy.context.scene.collection.objects.link(vide)
        vide.scale = (1.5, 1.5, 1.5)
        boite("Enfant").parent = vide
        r = controler()
        self.assertIn("héritée", constats(r, "echelles", "Enfant")[0]["message"])
        self.assertIn("non appliquée", constats(r, "echelles", "Parent")[0]["message"])


class Normales(Base):
    def etats(self, ob):
        return [c["valeurs"].get("etat") for c in constats(controler(), "normales", ob.name)]

    def test_cube(self):
        self.assertEqual(self.etats(boite("Bon")), [])
        self.assertEqual(self.etats(boite("Inv", faces=retourner(CUBE_F))), ["inverse"])

    def test_une_face(self):
        self.assertEqual(self.etats(boite("Mixte", faces=[CUBE_F[0][::-1]] + CUBE_F[1:])), ["incoherent"])

    def test_batiment_sans_plancher(self):
        self.assertEqual(self.etats(boite("Bon", dz=20, faces=CUBE_F[1:])), [])
        self.assertEqual(self.etats(boite("Inv", dz=20, faces=retourner(CUBE_F[1:]))), ["probablement_inverse"])
        self.assertEqual(self.etats(boite("Plat", dx=50, dy=50, dz=3, faces=retourner(CUBE_F[1:]))),
                         ["nappe_vers_le_bas"])

    def test_faces_non_soudees(self):
        for nom, faces, attendu in (("Bon", CUBE_F, []), ("Inv", retourner(CUBE_F), ["inverse"])):
            v = boite_v(900, 900, 0, 10, 10, 10)
            ob = objet(nom, [v[i] for f in faces for i in f], [tuple(range(4 * k, 4 * k + 4)) for k in range(6)])
            self.assertEqual(self.etats(ob), attendu)

    def test_nappe(self):
        self.assertEqual(self.etats(plan("Rue")), [])
        self.assertEqual(self.etats(plan("RueInv", faces=((3, 2, 1, 0),))), ["nappe_vers_le_bas"])

    def test_mur_simple_et_bassin_non_devines(self):
        objet("Mur", [(0, 0, 0), (5, 0, 0), (5, 0, 3), (0, 0, 3)], [(0, 1, 2, 3)])
        boite("Bassin", dz=8, faces=retourner([CUBE_F[0]] + CUBE_F[2:]))
        c = constats(controler(), "normales")
        self.assertEqual([x["gravite"] for x in c], ["non_verifie"])
        self.assertEqual({o["objet"] for o in c[0]["valeurs"]["objets"]}, {"Mur", "Bassin"})

    def test_echelle_negative_ne_retourne_pas_le_verdict(self):
        a, b = boite("Bon"), boite("Inv", faces=retourner(CUBE_F))
        a.scale = b.scale = (-1, 1, 1)
        self.assertEqual(self.etats(a), [])
        self.assertEqual(self.etats(b), ["inverse"])

    def test_un_batiment_retourne_dans_un_quartier(self):
        v, f = [], []
        for i in range(300):
            faces = retourner(CUBE_F) if i == 137 else CUBE_F
            f += [tuple(k + len(v) for k in face) for face in faces]
            v += boite_v(20 * i, 0, 0, 10, 10, 10)
        objet("Quartier", v, f)
        c = constats(controler(), "normales", "Quartier")
        self.assertEqual(len(c), 1)
        self.assertTrue(c[0]["message"].startswith("1 volume"))
        np.testing.assert_allclose(c[0]["valeurs"]["centres"][0], (2745, 5, 5), atol=0.01)


class Sol(Base):
    def test_sol_non_declare(self):
        plan("Terrain")
        boite("B")
        c = constats(controler(sol=()), "sol")
        self.assertEqual(c[0]["gravite"], "non_verifie")
        self.assertEqual(c[0]["valeurs"]["candidats"][0], "Terrain")

    def test_pose_flottant_enterre(self):
        plan()
        boite("Pose")
        boite("Fondations", x=30, z=-2)
        boite("Flotte", x=50, z=12)
        boite("Enterre", x=-50, z=-15)
        boite("Avion", x=-80, z=60)
        c = constats(controler(ignorer=["Avion*"]), "sol")
        self.assertEqual({x["objet"] for x in c}, {"Flotte", "Enterre"})
        self.assertAlmostEqual(constats(controler(), "sol", "Flotte")[0]["valeurs"]["ecart"], 12, 3)
        self.assertAlmostEqual(constats(controler(), "sol", "Enterre")[0]["valeurs"]["ecart"], -5, 3)

    def test_appui_de_proche_en_proche(self):
        plan()
        boite("Immeuble", dz=20)
        boite("Balcon", x=3, y=-1, z=8, dx=3, dy=1, dz=0.2)
        boite("Pot", x=4, y=-0.6, z=8.2, dx=0.3, dy=0.3, dz=0.3)
        boite("Decolle", x=3, y=-1.5, z=14, dx=3, dy=1, dz=0.2)
        self.assertEqual([c["objet"] for c in constats(controler(), "sol")], ["Decolle"])

    def test_relief(self):
        objet("Sol", [(-50, -50, 0), (50, -50, 20), (50, 50, 20), (-50, 50, 0)], [(0, 1, 2, 3)])
        boite("Haut", x=30, z=15.5, dx=5)
        boite("Bas", x=-40, z=15.5, dx=5)
        self.assertEqual([c["objet"] for c in constats(controler(), "sol")], ["Bas"])

    def test_hors_emprise_et_loin(self):
        plan()
        boite("Loin", x=30000)
        c = constats(controler(), "sol")
        self.assertEqual({x["gravite"] for x in c}, {"avertissement", "non_verifie"})

    def test_masque_et_motif_absent(self):
        plan()
        boite("Cache").hide_viewport = True
        c = constats(controler(sol=["Sol", "Chaussee*"]), "sol")
        self.assertEqual([x["gravite"] for x in c], ["non_verifie"] * 2)
        self.assertEqual(c[0]["valeurs"]["objets"], ["Cache"])

    def test_instances(self):
        plan()
        arbre = boite("Arbre", dx=1, dy=1, dz=5)
        col = bpy.data.collections.new("Asset")
        col.objects.link(arbre)
        bpy.context.scene.collection.objects.unlink(arbre)
        for nom, z in (("ArbrePose", 0), ("ArbreVole", 9)):
            e = bpy.data.objects.new(nom, None)
            e.instance_type, e.instance_collection = "COLLECTION", col
            e.location = (0, 0, z) if z else (20, 0, 0)
            bpy.context.scene.collection.objects.link(e)
        r = controler(liste=[cote("hauteur", 5, "ArbreVole")])
        self.assertEqual([c["objet"] for c in constats(r, "sol")], ["Arbre (instance de ArbreVole)"])
        self.assertEqual(r["mesures"][0]["statut"], "conforme")

    def test_courbe_comptee_une_fois(self):
        courbe = bpy.data.curves.new("Cable", "CURVE")
        courbe.dimensions, courbe.bevel_depth = "3D", 0.1
        s = courbe.splines.new("POLY")
        s.points.add(1)
        s.points[1].co = (0, 9, 5, 1)
        for nom, x in (("CableA", 0), ("CableB", 5)):
            ob = bpy.data.objects.new(nom, courbe)
            ob.location.x = x
            bpy.context.scene.collection.objects.link(ob)
        self.assertEqual(controler()["nombre_elements"], 2)

    def test_instances_de_noeuds_geometriques(self):
        arbre = bpy.data.node_groups.new("Semis", "GeometryNodeTree")
        arbre.interface.new_socket("Geometry", in_out="OUTPUT", socket_type="NodeSocketGeometry")
        points = arbre.nodes.new("GeometryNodeMeshLine")
        points.inputs["Count"].default_value = 4
        points.inputs["Offset"].default_value = (5, 0, 20)
        cube = arbre.nodes.new("GeometryNodeMeshCube")
        poser = arbre.nodes.new("GeometryNodeInstanceOnPoints")
        sortie = arbre.nodes.new("NodeGroupOutput")
        arbre.links.new(points.outputs["Mesh"], poser.inputs["Points"])
        arbre.links.new(cube.outputs["Mesh"], poser.inputs["Instance"])
        arbre.links.new(poser.outputs["Instances"], sortie.inputs[0])
        plan()
        boite("Semeur").modifiers.new("GN", "NODES").node_group = arbre
        r = controler(liste=[cote("hauteur", 61, "Semeur")])
        self.assertEqual(r["mesures"][0]["statut"], "conforme")
        self.assertEqual(len(constats(r, "sol")), 3)


class Cotes(Base):
    def mesure(self, c):
        return controler(liste=[c])["mesures"][0]

    def test_facade_tournee(self):
        ob = boite("Facade", dx=18.47, dy=0.4, dz=15)
        ob.rotation_euler.z = math.radians(33)
        self.assertAlmostEqual(self.mesure(cote("longueur", 18.47, "Facade"))["mesure"], 18.47, 3)
        self.assertAlmostEqual(self.mesure(cote("largeur", 0.4, "Facade"))["mesure"], 0.4, 3)
        r = controler(liste=[cote("longueur", 18.60, "Facade", tolerance=0.05)])
        self.assertEqual((r["verdict"], r["mesures"][0]["statut"]), ("ecarts", "ecart"))
        self.assertAlmostEqual(r["mesures"][0]["ecart"], -0.13, 3)

    def test_tour_en_morceaux_et_echelle(self):
        boite("Tour.fut", dz=60)
        boite("Tour.fleche", x=4, y=4, z=60, dx=1, dy=1, dz=17.5).scale.z = 1
        self.assertEqual(self.mesure(cote("hauteur", 77.5, "Tour.*"))["statut"], "conforme")
        bpy.data.objects["Tour.fut"].scale.z = 2
        self.assertAlmostEqual(self.mesure(cote("hauteur", 120, "Tour.fut"))["mesure"], 120, 3)

    def test_bassin(self):
        v = [(3.74 * math.cos(math.tau * i / 64), 3.74 * math.sin(math.tau * i / 64), 0) for i in range(64)]
        objet("Bassin", v, [tuple(range(64))])
        self.assertAlmostEqual(self.mesure(cote("diametre", 7.48, "Bassin"))["mesure"], 7.48, 3)

    def test_distance(self):
        for nom, x in (("Pilier.G", 10), ("Pilier.D", 13)):
            ob = bpy.data.objects.new(nom, None)
            ob.location.x = x
            bpy.context.scene.collection.objects.link(ob)
        self.assertEqual(self.mesure(cote("distance", 3, "Pilier.G", "Pilier.D"))["statut"], "conforme")

    def test_filtres(self):
        ob = objet("Immeuble", boite_v(0, 0, 0, 18, 1, 10) + boite_v(0, 1, 0, 40, 9, 10),
                   CUBE_F + [tuple(i + 8 for i in f) for f in CUBE_F])
        for m in ("Mur", "Jaune"):
            ob.data.materials.append(bpy.data.materials.new(m))
        for p in ob.data.polygons:
            p.material_index = 1 if p.index < 6 else 0
        ob.vertex_groups.new(name="facade").add(list(range(8)), 1.0, "REPLACE")
        self.assertEqual(self.mesure(cote("longueur", 40, "Immeuble"))["statut"], "conforme")
        self.assertEqual(self.mesure(cote("longueur", 18, "Immeuble", materiau="Jaune"))["statut"], "conforme")
        self.assertEqual(self.mesure(cote("longueur", 18, "Immeuble", groupe_sommets="facade"))["statut"], "conforme")
        self.assertEqual(self.mesure(cote("longueur", 18, "Immeuble", materiau="Bleu"))["statut"], "non_verifie")

    def test_modificateur_pris_en_compte(self):
        m = boite("Rang").modifiers.new("Array", "ARRAY")
        m.count = 3
        self.assertAlmostEqual(self.mesure(cote("longueur", 30, "Rang"))["mesure"], 30, 3)

    def test_absent_n_est_jamais_conforme(self):
        plan()
        r = controler(liste=[cote("hauteur", 95, "Tour*")])
        self.assertEqual((r["verdict"], r["mesures"][0]["mesure"]), ("incomplet", None))

    def test_fichier_livre(self):
        c = cotes.lire(os.path.join(RACINE, "cotes_grenoble.json"))
        self.assertEqual([x["valeur"] for x in c["cotes"]], [18.47, 16.46, 7.48, 3.0, 95.0])

    def test_fichiers_refuses(self):
        bon = cote("hauteur", 95, "T")
        for c in ({**bon, "valeur": float("nan")}, {**bon, "valeur": True}, {**bon, "tolerence": 1},
                  {**bon, "type": "taille"}, {**bon, "objets": "T"}, {**bon, "valeur": -1},
                  {**bon, "type": "distance"}):
            with self.assertRaises(cotes.ErreurCotes, msg=str(c)):
                cotes.valider({"version": 1, "cotes": [c]})
        with self.assertRaises(cotes.ErreurCotes):
            cotes.valider({"version": 1, "cotes": [bon, bon]})


class LectureSeule(Base):
    def scene_chargee(self):
        plan()
        boite("Flotte", z=9, faces=retourner(CUBE_F)).scale = (2, -1, 1)
        boite("Pose").modifiers.new("Array", "ARRAY")
        boite("Cache").hide_set(True)
        courbe = bpy.data.curves.new("Cable", "CURVE")
        courbe.dimensions, courbe.bevel_depth = "3D", 0.1
        s = courbe.splines.new("POLY")
        s.points.add(1)
        s.points[0].co, s.points[1].co = (0, 0, 0, 1), (0, 9, 5, 1)
        bpy.context.scene.collection.objects.link(bpy.data.objects.new("Cable", courbe))

    def test_rien_ne_change(self):
        self.scene_chargee()
        with tempfile.TemporaryDirectory() as d:
            blend, sortie, ref = (os.path.join(d, n) for n in ("a.blend", "r.json", "c.json"))
            bpy.ops.wm.save_as_mainfile(filepath=blend)
            bpy.ops.wm.open_mainfile(filepath=blend)
            with open(ref, "w", encoding="utf-8") as f:
                json.dump({"version": 1, "sol": {"objets": ["Sol"]},
                           "cotes": [cote("hauteur", 10, "Pose")]}, f)
            avant, disque = etat_scene(), lancer_controle.empreinte(blend)
            modifie = bpy.data.is_dirty   # déjà vrai à l'ouverture avec le module bpy 4.x
            self.assertEqual(lancer_controle.principal(["--cotes", ref, "--rapport", sortie]), 1)
            self.assertEqual(lancer_controle.principal(["--lister", "pose"]), 0)
            self.assertEqual(etat_scene(), avant)
            self.assertEqual(bpy.data.is_dirty, modifie)
            self.assertEqual(lancer_controle.empreinte(blend), disque)
            with open(sortie, encoding="utf-8") as f:
                r = json.load(f)
            self.assertEqual(r["mesures"][0]["statut"], "conforme")
            # Un rapport peut être remplacé, un fichier de cotes ou un .blend jamais.
            rapport.ecrire(r, sortie)
            for interdit in (ref, blend):
                with self.assertRaises(ValueError):
                    rapport.ecrire(r, interdit)

    def test_empreinte_sensible(self):
        self.scene_chargee()
        avant = etat_scene()
        bpy.data.meshes["Pose"].vertices[0].co.x += 0.001
        self.assertNotEqual(etat_scene(), avant)

    def test_aucun_operateur_dans_l_analyse(self):
        for nom in ("analyse.py", "geometrie.py", "cotes.py", "rapport.py", "__init__.py"):
            with open(os.path.join(RACINE, "controle_echelle", nom), encoding="utf-8") as f:
                arbre = ast.parse(f.read())
            self.assertFalse([n.lineno for n in ast.walk(arbre) if isinstance(n, ast.Attribute) and n.attr == "ops"],
                             nom)


if __name__ == "__main__":
    resultat = unittest.main(argv=["test_controle"], exit=False, verbosity=1).result
    sys.stdout.flush()
    sys.exit(0 if resultat.wasSuccessful() else 1)
