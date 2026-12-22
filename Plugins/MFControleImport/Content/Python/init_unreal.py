"""Lancé par l'éditeur au démarrage : ajoute le menu Outils > Contrôle d'import."""
import unreal

import mf_controle_import


def _ajouter_menu():
    menus = unreal.ToolMenus.get()
    outils = menus.extend_menu("LevelEditor.MainMenu.Tools")
    menu = outils.add_sub_menu("MFControleImport", "MotorFighterz", "MFControleImport",
                               "Contrôle d'import", "Lot témoin Blender vers Unreal, lecture seule")
    commandes = [(cle, phase.titre, "lancer(%r, dialogue=True)" % cle)
                 for cle, phase in mf_controle_import.PHASES.items()]
    commandes.append(("bilan", "Bilan de la campagne", "bilan(dialogue=True)"))
    for cle, titre, appel in commandes:
        entree = unreal.ToolMenuEntry(name="MFControleImport_" + cle, type=unreal.MultiBlockType.MENU_ENTRY)
        entree.set_label(titre)
        entree.set_string_command(unreal.ToolMenuStringCommandType.PYTHON, "",
                                  "import mf_controle_import; mf_controle_import." + appel)
        menu.add_menu_entry("Phases", entree)
    menus.refresh_all_widgets()


try:
    _ajouter_menu()
except Exception as erreur:  # le menu est un confort : les commandes « py » restent utilisables sans lui
    unreal.log_warning("MFControleImport : menu non créé (%s). Utiliser les commandes du README." % erreur)
