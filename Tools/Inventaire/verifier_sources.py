"""Quels fichiers cites par le code existent sur ce PC ? LECTURE SEULE.

Le script releve dans Source/, Config/ et Tools/ les fichiers que le code cite ou charge (scripts Blender de
SourceArt/, assets de Content/, donnees et cache de Grenoble), puis regarde lesquels existent dans le projet Unreal.
Il n'ecrit, ne deplace, n'efface et n'envoie rien : tout sort dans la console.

Usage (Python 3.9 ou plus, rien a installer) :
  python verifier_sources.py --projet "D:\\chemin\\du\\projet Unreal"
  python verifier_sources.py --projet ... --chercher "D:\\Blender"   (cherche aussi les absents, par nom, ailleurs)
  python verifier_sources.py --projet ... --detail                  (liste aussi tous les fichiers presents)

Sans --projet, le projet est le dossier qui contient ce Tools/.
"""
import argparse
import os
import re
import subprocess
import sys
import time
from pathlib import Path

DEPOT = Path(__file__).resolve().parents[2]
CODE = (".h", ".cpp", ".inl", ".cs", ".ini", ".py")

SCRIPTS = "Scripts et manifeste SourceArt"
DONNEES = "Donnees de Grenoble"
CACHE = "Cache des donnees d'origine"
MAISON = "Assets du projet"
ORIGINES = "Dossiers sources des pilotes"
TIERS = "Assets tiers (Fab, Epic)"
CONSEILS = {
    SCRIPTS: "a ajouter au depot, apres relecture ; sauvegarder aussi les .blend et textures qui vont avec",
    DONNEES: "ne pas ajouter : refaisables avec Tools/Grenoble, copie dans le ZIP de donnees de la release alpha.6",
    CACHE: "sauvegarder hors du depot : Overture retire ses anciennes versions",
    MAISON: "sauvegarder hors du depot (prive) : trop lourds, et certains contiennent du Fab ou du MetaHuman",
    ORIGINES: "sauvegarder hors du depot (prive), ne jamais publier",
    TIERS: "ne jamais ajouter au depot (licence) ; noter la liste des packs pour les retelecharger",
}

# Les noms que le code compose a l'execution : (chemin, fichier qui les compose, texte a y retrouver).
ART = "Content/MotorFighterz/Art/"
_GARAGE = "Source/MotorFighterz/Drag/MFGarageSubsystem.cpp"
_RIDER = "Source/MotorFighterz/Drag/MFDragRider.cpp"
_META = "Source/MotorFighterz/Drag/MFDragRiderMetaHuman.cpp"
_MOUNT = "Source/MotorFighterz/Drag/MFGrenoblePilotMount.cpp"
_FIT = "Source/MotorFighterz/Drag/MFGarage38FabFitEditor.cpp"
_GRENOBLE = "Tools/Grenoble/"


def noms_composes():
    for dossier, prefixe in (("Scooters", "SM_ScooterMint"), ("Scooters", "SM_ScooterPearl"), ("Scooters", "SM_Scooter38"),
                             ("Scooters", "SM_ScooterOrange"), ("Cross", "SM_RM91")):
        for partie in ("Body", "Front", "Rear", "Rider"):
            yield f"{ART}{dossier}/{prefixe}_{partie}.uasset", _GARAGE, f'TEXT("{prefixe}")'
    for prefixe in ("SM_MF_Rider", "SM_MF_RiderDjeff"):
        for pose in ("SeatStand", "KneeBar", "Highchair", "NoHands", "NoFooter", "Superman", "HeelClicker", "CanCan",
                     "NacNac", "RockSolid"):
            yield f"Content/MotorFighterz/Bike/Poses/{prefixe}_{pose}.uasset", _RIDER, f'TEXT("{pose}")'
    for racine in ("PilotesEquipeFab", "PilotesAssembles"):
        for modele, clip in (("MH_Vivy_Garage38", "Vivy/AS_Vivy_Stunt38_Fit"),
                             ("MH_DjeffRei_Garage38", "DjeffRei/AS_DjeffRei_Beta38_Fit")):
            yield f"{ART}{racine}/{modele}/BP_{modele}.uasset", _META, modele
            yield f"{ART}{racine}/{modele}/Body/SKM_{modele}_BodyMesh.uasset", _FIT, modele
            yield f"{ART}{racine}/MotoPoses/{clip}.uasset", _META, clip.split("/")[1]
    for nom in ("Kenzo", "Mila", "Sacha", "Nours", "Lina", "Tibo"):
        yield f"{ART}PilotesGrenoble/MH_{nom}_Grenoble/BP_MH_{nom}_Grenoble.uasset", _MOUNT, f"MH_{nom}_Grenoble"
        yield f"{ART}PilotesGrenoble/MotoPoses/AS_{nom}_Grenoble_Fit.uasset", _MOUNT, f"AS_{nom}_Grenoble_Fit"
    for nom, script, texte in (
            ("dem_N45E005.tif", "build_grenoble.py", "dem_N45E005.tif"),
            ("buildings.parquet", "build_grenoble.py", '"buildings": ('),
            ("roads.parquet", "build_grenoble.py", '"roads": ('),
            ("water.parquet", "build_grenoble.py", '"water": ('),
            ("rails.parquet", "build_grenoble_tram.py", '"rails":'),
            ("transit.parquet", "build_grenoble_tram.py", '"transit":'),
            ("road_rules.parquet", "build_grenoble_circulation.py", "road_rules.parquet"),
            ("road_names.parquet", "build_grenoble_courses.py", "road_names.parquet"),
            ("gtfs_mreso.zip", "build_grenoble_bus.py", "gtfs_mreso.zip")):
        yield f"{_GRENOBLE}cache/{nom}", _GRENOBLE + script, texte


ASSET = re.compile(r"/Game/([\w/\-]+)/(\w+)\.\2\b")
CARTE = re.compile(r"/Game/([\w/]+/Maps/\w+)")
DONNEE = re.compile(r"\bgrenoble(?:_\w+)?\.(?:mfgeo|mfrm|json|png)\b")
MATIERE = re.compile(r'TEXT\("(M_(?:Nossen|Garage38)\w+)"\)')
SOURCEART = re.compile(r"SourceArt/([\w/]+\.\w+)")
SCRIPT = re.compile(r"(?:\w+/)*(?:make|build)_\w+\.py\b")
DOSSIER = re.compile(r'DirectoriesToNeverCook=\(Path="/Game/([^"]+)"')


def groupe(chemin):
    if chemin.startswith("SourceArt/"):
        return SCRIPTS
    if chemin.startswith("Content/NossenData/"):
        return DONNEES
    if chemin.startswith(_GRENOBLE):
        return CACHE
    return MAISON if chemin.startswith("Content/MotorFighterz/") else TIERS


def relever(depot):
    """{chemin attendu: (groupe, [fichier:ligne, ...])} pour tout ce que le code cite."""
    lignes = []
    for racine in ("Source", "Config", "Tools"):
        for f in sorted((depot / racine).rglob("*")):
            rel = f.relative_to(depot)
            if f.suffix in CODE and f.is_file() and not {"Inventaire", ".venv", "cache"} & set(rel.parts):
                for n, texte in enumerate(f.read_text(encoding="utf-8-sig", errors="replace").splitlines(), 1):
                    lignes.append((rel.as_posix(), n, texte))

    cites = {}

    def citer(chemin, fichier, n, categorie=None):
        ou = cites.setdefault(chemin, (categorie or groupe(chemin), []))[1]
        if f"{fichier}:{n}" not in ou:
            ou.append(f"{fichier}:{n}")

    locaux = {f.name for f in (depot / "Tools/Grenoble").glob("*.py")}
    complets = {}       # nom seul -> chemin complet cite ailleurs : "make_supermoto.py" est dans SourceArt/Bike
    for _, _, texte in lignes:
        for m in SOURCEART.finditer(texte):
            complets[m[1].rsplit("/", 1)[-1]] = "SourceArt/" + m[1]
    for fichier, n, texte in lignes:
        for m in SOURCEART.finditer(texte):
            citer("SourceArt/" + m[1], fichier, n)
        for m in SCRIPT.finditer(texte):
            nom = m[0].rsplit("/", 1)[-1]
            if nom in locaux:
                continue
            citer(complets.get(nom) or "SourceArt/" + m[0].removeprefix("SourceArt/"), fichier, n)
        for m in ASSET.finditer(texte):
            if "/Maps" not in m[1]:
                citer(f"Content/{m[1]}/{m[2]}.uasset", fichier, n)
        for m in CARTE.finditer(texte):
            citer(f"Content/{m[1]}.umap", fichier, n)
        for m in DONNEE.finditer(texte):
            citer("Content/NossenData/Grenoble/" + m[0], fichier, n)
        for m in MATIERE.finditer(texte):
            citer(f"{ART}NossenLook/{m[1]}.uasset", fichier, n)
        for m in DOSSIER.finditer(texte):
            citer(f"Content/{m[1]}/", fichier, n, ORIGINES)
    for chemin, source, texte in noms_composes():
        trouve = [n for f, n, t in lignes if f == source and texte in t]
        for n in trouve:
            citer(chemin, source, n)
        if not trouve:
            print(f"ATTENTION : {texte} n'est plus dans {source}, mettre noms_composes() a jour ({chemin})")
    return cites


def suivis_par_git(depot):
    try:
        r = subprocess.run(["git", "-C", str(depot), "ls-files", "-z"], capture_output=True, check=True)
        return set(r.stdout.decode("utf-8", "replace").split("\0"))
    except (OSError, subprocess.CalledProcessError):
        return set()


def parcourir(racine):
    """Fichiers sous racine, sans suivre les liens ni entrer dans les dossiers que l'editeur regenere."""
    for dossier, sous, noms in os.walk(racine, onerror=lambda e: print(f"  (illisible : {e.filename})")):
        sous[:] = [d for d in sous if d not in {"DerivedDataCache", "Intermediate", "Saved", ".git", "node_modules"}]
        for nom in noms:
            yield Path(dossier) / nom


def taille(octets):
    return f"{octets / 1e6:.1f} Mo" if octets >= 1e5 else f"{octets / 1e3:.1f} Ko"


def etat(chemin):
    """Description si le fichier (ou un dossier non vide) existe, sinon None."""
    if chemin.is_file():
        s = chemin.stat()
        return f"{taille(s.st_size)}, {time.strftime('%Y-%m-%d', time.localtime(s.st_mtime))}"
    if chemin.is_dir():
        tailles = [f.stat().st_size for f in parcourir(chemin) if f.is_file()]
        return f"{len(tailles)} fichiers, {taille(sum(tailles))}" if tailles else None
    return None


SENSIBLE = re.compile(r"[A-Za-z]:[\\/]+Users[\\/]|/home/\w|password|passwd|api[_-]?key|secret|token|[\w.]+@[\w-]+\.\w", re.I)


def bilan_sourceart(projet, cites):
    racine = projet / "SourceArt"
    print("\n== Tout ce que contient SourceArt ==")
    if not racine.is_dir():
        print(f"  Pas de dossier {racine}")
        return
    par_type, scripts = {}, []
    for f in parcourir(racine):
        if f.is_file():
            nombre, total = par_type.get(f.suffix.lower(), (0, 0))
            par_type[f.suffix.lower()] = nombre + 1, total + f.stat().st_size
            if f.suffix.lower() in (".py", ".json"):
                scripts.append(f)
    for ext, (nombre, total) in sorted(par_type.items(), key=lambda x: -x[1][1]):
        print(f"  {ext or '(sans extension)':<18} {nombre:>5} fichiers  {taille(total)}")
    print("\n  Scripts et JSON que le code ne cite pas (le depot ne pouvait pas les connaitre) :")
    autres = [f for f in sorted(scripts) if f.relative_to(projet).as_posix() not in cites]
    for f in autres:
        print("   ", f.relative_to(projet).as_posix())
    if not autres:
        print("    aucun")
    print("\n  A relire avant publication (chemin personnel, adresse ou mot de passe possible) :")
    alertes = 0
    for f in sorted(scripts):
        for n, texte in enumerate(f.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            m = SENSIBLE.search(texte)
            if m:
                alertes += 1
                print(f"    {f.relative_to(projet).as_posix()}:{n}")
    if not alertes:
        print("    rien repere (ce filtre simple ne remplace pas une relecture)")


def main():
    p = argparse.ArgumentParser(description="Fichiers cites par le code : presents ou absents. Lecture seule.")
    p.add_argument("--projet", type=Path, default=DEPOT, help="dossier du projet Unreal (celui du .uproject)")
    p.add_argument("--chercher", type=Path, action="append", default=[], help="autre dossier ou chercher les absents")
    p.add_argument("--detail", action="store_true", help="lister aussi les fichiers presents de chaque groupe")
    a = p.parse_args()
    for flux in (sys.stdout, sys.stderr):
        flux.reconfigure(errors="replace")      # un nom de fichier exotique ne doit pas arreter le bilan
    for dossier in [a.projet, *a.chercher]:
        if not dossier.is_dir():
            p.error(f"dossier introuvable : {dossier}")
    projet = a.projet.resolve()
    if not any(projet.glob("*.uproject")):
        print("ATTENTION : pas de .uproject dans ce dossier, est-ce le bon ?")
    if not (DEPOT / "Source").is_dir():
        p.error(f"pas de dossier Source dans {DEPOT} : laisser ce script dans Tools/Inventaire du depot")

    cites, suivis = relever(DEPOT), suivis_par_git(DEPOT)
    etats = {c: etat(projet / c) for c in cites}
    absents = {Path(c).name.lower() for c, e in etats.items() if e is None and not c.endswith("/")}
    ailleurs = {}
    if absents:
        for racine in [projet, *a.chercher]:
            for f in parcourir(racine.resolve()):
                if f.name.lower() in absents:
                    ailleurs.setdefault(f.name.lower(), set()).add(str(f))

    print(f"Code lu dans   : {DEPOT}\nProjet regarde : {projet}\nRien n'est ecrit ni envoye.")
    resume = []
    for g in CONSEILS:
        chemins = sorted(c for c in cites if cites[c][0] == g)
        manquants = [c for c in chemins if etats[c] is None]
        resume.append(f"  {g:<34} {len(chemins) - len(manquants):>3} presents, {len(manquants):>3} absents")
        print(f"\n== {g} : {len(chemins)} cites, {len(manquants)} absents ==\n   Conseil : {CONSEILS[g]}")
        for c in chemins:
            if etats[c] and not (a.detail or g in (SCRIPTS, CACHE, ORIGINES)):
                continue
            depot = ", deja dans le depot" if c in suivis else ""
            print(f"  [{'PRESENT' if etats[c] else 'ABSENT '}] {c}" + (f"  ({etats[c]}{depot})" if etats[c] else ""))
            if etats[c] is None:
                ou = cites[c][1]
                print(f"            cite dans {', '.join(ou[:3])}" + (f" et {len(ou) - 3} autres" if len(ou) > 3 else ""))
                for f in sorted(ailleurs.get(Path(c).name.lower(), ())):
                    print(f"            meme nom trouve ici : {f}")
    bilan_sourceart(projet, cites)
    print("\n== Resume ==\n" + "\n".join(resume))


if __name__ == "__main__":
    main()
