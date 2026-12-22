"""Contrôle en ligne de commande, sans installer l'add-on et sans jamais enregistrer le .blend.

  blender --background Grenoble.blend --python lancer_controle.py -- --cotes cotes_grenoble.json --rapport rapport.json
  blender --background Grenoble.blend --python lancer_controle.py -- --lister perret

Codes de sortie : 0 conforme, 1 écarts ou points à vérifier, 2 contrôle incomplet, 3 échec de l'outil.
"""
import argparse
import hashlib
import os
import sys
import traceback

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import bpy  # noqa: E402

from controle_echelle import analyse, cotes, rapport  # noqa: E402


def empreinte(chemin):
    h = hashlib.sha256()
    with open(chemin, "rb") as f:
        while bloc := f.read(1 << 22):
            h.update(bloc)
    return h.hexdigest()


def principal(argv):
    p = argparse.ArgumentParser(prog="lancer_controle.py", description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--cotes", help="fichier JSON des cotes de référence")
    p.add_argument("--rapport", help="fichier JSON à écrire")
    p.add_argument("--lister", metavar="MOTIF", help="lister noms et dimensions des objets, puis s'arrêter")
    a = p.parse_args(argv)
    if a.lister is not None:
        for nom, dim in analyse.lister(bpy.context, a.lister):
            print(f"{nom}\t" + " × ".join(f"{d:.3f}" for d in dim) + " m")
        return 0
    config = cotes.lire(a.cotes) if a.cotes else cotes.vide()
    if a.rapport:
        rapport.verifier_chemin(a.rapport)   # avant l'analyse, qui peut être longue
    blend = bpy.data.filepath
    avant = empreinte(blend) if blend else None
    r = analyse.controler(bpy.context, config)
    r["sha256_blend"] = {"avant": avant, "apres": empreinte(blend) if blend else None}
    print(rapport.texte(r))
    if a.rapport:
        rapport.ecrire(r, a.rapport)
    if r["sha256_blend"]["avant"] != r["sha256_blend"]["apres"]:
        raise RuntimeError("Le fichier .blend a changé sur le disque pendant le contrôle")
    return rapport.code_sortie(r)


if __name__ == "__main__":
    for flux in (sys.stdout, sys.stderr):
        if hasattr(flux, "reconfigure"):
            flux.reconfigure(encoding="utf-8", errors="replace")
    try:
        code = principal(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    except SystemExit as e:           # argparse
        code = 3 if e.code else 0
    except Exception:
        traceback.print_exc()
        code = 3
    sys.stdout.flush()
    sys.exit(code)
