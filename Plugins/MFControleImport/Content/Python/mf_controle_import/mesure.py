"""Lecture du témoin dans l'éditeur. Seul module qui interroge la scène ; il n'appelle que des lectures.

Le format produit est celui de unreal_mesurer_temoin.py (kit du 22 décembre 2026), lu par controle_temoin.py.
"""
import math

import unreal

from .analyse import REFERENCE

# Ordre des champs de unreal.HitResult.to_tuple(), d'après la documentation Python d'Epic (5.1).
BLOQUANT, POINT_IMPACT, NORMALE_IMPACT, ACTEUR_TOUCHE = 0, 5, 7, 9


def _xyz(v):
    return [v.x, v.y, v.z]


def _paquets_modifies():
    outils = unreal.EditorLoadingAndSavingUtils
    return {p.get_name() for p in list(outils.get_dirty_map_packages()) + list(outils.get_dirty_content_packages())}


def _geometrie(mesh):
    sommets, triangles, normales = [], [], []
    for section in range(mesh.get_num_sections(0)):
        v, t, n, _, _ = unreal.ProceduralMeshLibrary.get_section_from_static_mesh(mesh, 0, section)
        base = len(sommets)
        sommets += [_xyz(p) for p in v]
        normales += [_xyz(p) for p in n]
        triangles += [base + i for i in t]
    return sommets, triangles, normales


def _acteur_unique(mesh):
    acteurs = [a for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
               if isinstance(a, unreal.StaticMeshActor) and a.static_mesh_component.static_mesh == mesh]
    if len(acteurs) != 1:
        raise RuntimeError("Il faut exactement un acteur témoin dans le niveau, trouvé : %d." % len(acteurs))
    return acteurs[0]


def _verifier_lecture_impact(champs, depart, arrivee):
    """Refuse un impact hors du segment tracé : l'ordre des champs aurait changé."""
    if not (isinstance(champs[POINT_IMPACT], unreal.Vector) and isinstance(champs[NORMALE_IMPACT], unreal.Vector)):
        raise RuntimeError("HitResult.to_tuple() n'a pas l'ordre attendu : adapter mesure.py.")
    p = _xyz(champs[POINT_IMPACT])
    if abs(math.dist(depart, p) + math.dist(p, arrivee) - math.dist(depart, arrivee)) > 0.1:
        raise RuntimeError("Impact hors du segment tracé (%s) : ordre de HitResult.to_tuple() à vérifier." % p)


def _tracer(monde, trace, decalage, complexe, acteur, obstacles):
    depart = [a + b for a, b in zip(trace["depart"], decalage)]
    arrivee = [a + b for a, b in zip(trace["arrivee"], decalage)]
    impact = unreal.SystemLibrary.line_trace_single(
        monde, unreal.Vector(*depart), unreal.Vector(*arrivee), unreal.TraceTypeQuery.TRACE_TYPE_QUERY1,
        complexe, [], unreal.DrawDebugTrace.NONE, True)
    if not impact:
        return None
    champs = impact.to_tuple()
    if not champs[BLOQUANT]:
        return None
    _verifier_lecture_impact(champs, depart, arrivee)
    touche = champs[ACTEUR_TOUCHE]
    if touche != acteur:
        obstacles.add(touche.get_name() if isinstance(touche, unreal.Actor) else "acteur non identifié")
    return {"point": _xyz(champs[POINT_IMPACT]), "normal": _xyz(champs[NORMALE_IMPACT])}


def _importeur(mesh):
    """Classe des données d'import : elle distingue l'importeur FBX historique d'Interchange."""
    try:
        donnees = mesh.get_editor_property("asset_import_data")
        return type(donnees).__name__ if donnees else "non relevé"
    except Exception as erreur:
        unreal.log_warning("Importeur non relevé : %s" % erreur)
        return "non relevé"


def mesurer(asset, decalage):
    """Mesure l'asset et son unique acteur, attendu à la position decalage (cm)."""
    avant = _paquets_modifies()
    mesh = unreal.load_asset(asset)
    if not isinstance(mesh, unreal.StaticMesh):
        raise RuntimeError("Static Mesh introuvable : " + asset)
    outils = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    if outils.get_nanite_settings(mesh).get_editor_property("enabled"):
        raise RuntimeError("Nanite est activé sur le témoin : réimporter avec Nanite désactivé.")

    acteur = _acteur_unique(mesh)
    transformation = acteur.static_mesh_component.get_world_transform()
    rotation = transformation.rotation.rotator()
    monde = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    sommets, triangles, normales = _geometrie(mesh)
    obstacles = set()
    traces = {mode: {nom: _tracer(monde, trace, decalage, complexe, acteur, obstacles)
                     for nom, trace in REFERENCE["traces_unreal"].items()}
              for mode, complexe in (("simple", False), ("complexe", True))}
    return {
        "moteur": unreal.SystemLibrary.get_engine_version(),
        "importeur": _importeur(mesh),
        "vertices": sommets, "triangles": triangles, "normals": normales,
        "acteur": {"location": _xyz(transformation.translation),
                   "rotation": [rotation.roll, rotation.pitch, rotation.yaw],
                   "scale": _xyz(transformation.scale3d)},
        "build_scale": _xyz(outils.get_lod_build_settings(mesh, 0).get_editor_property("build_scale3d")),
        "convexes": outils.get_convex_collision_count(mesh),
        "traces": traces,
        "obstacles": sorted(obstacles),
        "paquets_modifies": sorted(_paquets_modifies() - avant),
    }
