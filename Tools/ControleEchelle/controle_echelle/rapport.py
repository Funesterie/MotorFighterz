"""Mise en forme et écriture du rapport."""
import json
import os

CONTROLES = ("unites", "echelles", "normales", "sol", "cotes")
TITRES = {"unites": "Unités", "echelles": "Échelles", "normales": "Normales",
          "sol": "Sol et placement", "cotes": "Cotes"}
LIBELLES = {"conforme": "conforme", "incomplet": "incomplet", "a_verifier": "à vérifier", "ecarts": "écarts",
            "ecart": "écart", "erreur": "erreur", "avertissement": "avertissement", "non_verifie": "non vérifié"}


def statut(constats):
    graves = {c["gravite"] for c in constats}
    for g, s in (("erreur", "ecarts"), ("avertissement", "a_verifier"), ("non_verifie", "incomplet")):
        if g in graves:
            return s
    return "conforme"


def code_sortie(rapport):
    return {"conforme": 0, "incomplet": 2}.get(rapport["verdict"], 1)


def texte(rapport, maximum=20):
    lignes = [f"Contrôle 1:1 de {rapport['fichier'] or '(fichier non enregistré)'}, "
              f"scène « {rapport['scene']} »", f"VERDICT : {LIBELLES[rapport['verdict']]}"]
    for nom in CONTROLES:
        constats = [c for c in rapport["constats"] if c["controle"] == nom]
        lignes.append(f"\n{TITRES[nom]} : {LIBELLES[rapport['controles'][nom]]}")
        for c in constats[:maximum]:
            lignes.append(f"  [{LIBELLES[c['gravite']]}] {c['objet'] + ' : ' if c['objet'] else ''}{c['message']}")
        if len(constats) > maximum:
            lignes.append(f"  … et {len(constats) - maximum} autres, voir le rapport JSON")
    for m in rapport["mesures"]:
        if m["mesure"] is not None:
            lignes.append(f"  {m['libelle']} : {m['mesure']:.3f} m pour {m['valeur']:g} ± {m['tolerance']:g} m "
                          f"({LIBELLES[m['statut']]})")
    return "\n".join(lignes)


def verifier_chemin(chemin):
    """N'accepte qu'un .json neuf ou un ancien rapport de cet outil, jamais un fichier de cotes ou un .blend."""
    if os.path.splitext(chemin)[1].lower() != ".json":
        raise ValueError("Le rapport doit être un fichier .json")
    if os.path.exists(chemin):
        try:
            with open(chemin, encoding="utf-8") as f:
                ancien = json.load(f)
        except (OSError, ValueError):
            ancien = None
        if not isinstance(ancien, dict) or ancien.get("outil") != "controle_echelle":
            raise ValueError(f"{chemin} existe et n'est pas un rapport de cet outil : rien n'est écrasé")


def ecrire(rapport, chemin):
    verifier_chemin(chemin)
    with open(chemin, "w", encoding="utf-8") as f:
        json.dump(rapport, f, ensure_ascii=False, indent=2, allow_nan=False)
        f.write("\n")
