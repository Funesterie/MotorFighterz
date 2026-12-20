# Cree (ou repare) la carte /Game/MotorFighterz/Maps/Grenoble : un niveau vide dont le mode de jeu
# est MFGrenobleGameMode. La ville elle-meme (relief, routes, batiments, lampadaires) est construite
# au lancement du jeu a partir de Content/NossenData/Grenoble/grenoble.mfgeo.
#
# Le dossier Content n'est pas versionne : si la carte disparait, la recreer avec (editeur ferme) :
#   UnrealEditor.exe MotorFighterz.uproject -ExecutePythonScript="<chemin>\Tools\Grenoble\creer_carte_grenoble.py"
# L'editeur s'ouvre, cree la carte, l'enregistre et se ferme tout seul.

import unreal

MAP_PATH = "/Game/MotorFighterz/Maps/Grenoble"
GAME_MODE = "/Script/MotorFighterz.MFGrenobleGameMode"


def world_settings_of(world):
    getter = getattr(world, "get_world_settings", None)
    if getter is not None:
        return getter()
    return unreal.GameplayStatics.get_actor_of_class(world, unreal.WorldSettings)


def main():
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        opened = levels.load_level(MAP_PATH)
    else:
        opened = levels.new_level(MAP_PATH)
    if not opened:
        raise RuntimeError("impossible d'ouvrir ou de creer " + MAP_PATH)

    game_mode = unreal.load_class(None, GAME_MODE)
    if game_mode is None:
        raise RuntimeError("classe introuvable : " + GAME_MODE + " (le projet est-il compile ?)")

    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    settings = world_settings_of(world)
    if settings is None:
        raise RuntimeError("reglages du monde introuvables")
    settings.set_editor_property("default_game_mode", game_mode)

    if not levels.save_current_level():
        raise RuntimeError("enregistrement de " + MAP_PATH + " refuse")
    unreal.log("Grenoble map ready: %s, game mode %s" % (
        MAP_PATH, settings.get_editor_property("default_game_mode").get_name()))


try:
    main()
except Exception as error:
    unreal.log_error("Grenoble map NOT created: %s" % error)
finally:
    unreal.SystemLibrary.quit_editor()
