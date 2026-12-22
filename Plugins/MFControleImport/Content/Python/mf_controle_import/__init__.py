"""Contrôle du lot témoin Blender vers Unreal. Lecture seule : écrit seulement dans Saved/ControleImport.

    import mf_controle_import
    mf_controle_import.lancer("import")
    mf_controle_import.bilan()
"""
import datetime
import json
import os
import traceback

from . import analyse, rapport
from .analyse import PHASES


def _dossier():
    import unreal
    saved = unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())
    dossier = os.path.join(saved, "ControleImport")
    os.makedirs(dossier, exist_ok=True)
    return dossier


def _publier(nom, verdict, texte, dialogue):
    import unreal
    chemin = os.path.join(_dossier(), nom + ".md")
    with open(chemin, "w", encoding="utf-8") as flux:
        flux.write(texte)
    journal = unreal.log if verdict in analyse.VERDICTS_REUSSIS else unreal.log_warning
    for ligne in texte.splitlines():
        journal(ligne)
    journal("Rapport : " + chemin)
    if dialogue:
        unreal.EditorDialog.show_message("Contrôle d'import", "%s\n\n%s" % (verdict, chemin),
                                         unreal.AppMsgType.OK)


def lancer(phase, asset=None, dialogue=False):
    """Mesure une phase du protocole, écrit son rapport et renvoie le verdict."""
    if phase not in PHASES:
        raise ValueError("Phase inconnue : %s. Choix : %s" % (phase, ", ".join(PHASES)))
    asset = asset or PHASES[phase].asset
    resultat = {"phase": phase, "asset": asset,
                "date": datetime.datetime.now().astimezone().isoformat(timespec="seconds")}
    try:
        from . import mesure
        mesures = mesure.mesurer(asset, analyse.decalage_cm(phase))
        with open(os.path.join(_dossier(), phase + ".mesure.json"), "w", encoding="utf-8") as flux:
            json.dump(mesures, flux, ensure_ascii=False, indent=1)
        resultat.update(analyse.analyser(mesures, phase))
    except Exception as erreur:
        # Une mesure qui échoue doit remplacer l'ancien résultat, jamais le laisser passer pour valable.
        resultat.update(verdict=analyse.IMPOSSIBLE, erreur=str(erreur), trace=traceback.format_exc())
    with open(os.path.join(_dossier(), phase + ".resultat.json"), "w", encoding="utf-8") as flux:
        json.dump(resultat, flux, ensure_ascii=False, indent=1)
    _publier(phase, resultat["verdict"], rapport.phase(resultat), dialogue)
    return resultat["verdict"]


def bilan(dialogue=False):
    """Rassemble le dernier résultat de chaque phase et renvoie le verdict de la campagne."""
    resultats = {}
    for phase in PHASES:
        chemin = os.path.join(_dossier(), phase + ".resultat.json")
        if os.path.isfile(chemin):
            with open(chemin, encoding="utf-8") as flux:
                resultats[phase] = json.load(flux)
    synthese = analyse.bilan(resultats)
    _publier("bilan", synthese["verdict"], rapport.bilan(synthese), dialogue)
    return synthese["verdict"]
