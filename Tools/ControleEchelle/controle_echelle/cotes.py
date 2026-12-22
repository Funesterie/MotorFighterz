"""Lecture et validation du fichier de cotes. Une faute de frappe doit arrêter, pas passer inaperçue."""
import json
import math

TYPES = ("hauteur", "etendue_x", "etendue_y", "etendue_z", "longueur", "largeur", "diametre", "distance")
REGLAGES = {
    "echelle": 1e-4,             # écart toléré autour d'une échelle de 1
    "contact_sol": 0.30,         # m : écart au sol encore considéré comme posé
    "contact_objets": 0.05,      # m : écart entre deux objets considérés en contact
    "distance_origine": 20000.0, # m : au-delà, la précision des coordonnées 32 bits se dégrade
}


class ErreurCotes(ValueError):
    pass


def _nombre(v, ou, zero=False):
    if isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v) or v < 0 or (v == 0 and not zero):
        raise ErreurCotes(f"{ou} : nombre {'positif ou nul' if zero else 'strictement positif'} attendu, reçu {v!r}")
    return float(v)


def _textes(v, ou):
    if not isinstance(v, list) or not all(isinstance(x, str) and x.strip() for x in v):
        raise ErreurCotes(f"{ou} : liste de noms attendue")
    return v


def _cles(d, permises, ou):
    if not isinstance(d, dict):
        raise ErreurCotes(f"{ou} : objet JSON attendu")
    inconnues = set(d) - set(permises)
    if inconnues:
        raise ErreurCotes(f"{ou} : clé inconnue {', '.join(sorted(inconnues))}")


def valider(brut):
    _cles(brut, ("version", "commentaire", "reglages", "sol", "cotes"), "fichier")
    if brut.get("version") != 1:
        raise ErreurCotes("version : 1 attendu")
    reglages = brut.get("reglages", {})
    _cles(reglages, REGLAGES, "reglages")
    reglages = {**REGLAGES, **{k: _nombre(v, f"reglages.{k}") for k, v in reglages.items()}}
    sol = brut.get("sol", {})
    _cles(sol, ("objets", "ignorer"), "sol")
    sol = {k: _textes(sol.get(k, []), f"sol.{k}") for k in ("objets", "ignorer")}

    cotes, vus = [], set()
    liste = brut.get("cotes", [])
    if not isinstance(liste, list):
        raise ErreurCotes("cotes : liste attendue")
    for i, c in enumerate(liste):
        ou = f"cotes[{i}]"
        _cles(c, ("id", "libelle", "type", "valeur", "tolerance", "source", "objets",
                  "materiau", "groupe_sommets"), ou)
        ident = c.get("id")
        if not isinstance(ident, str) or not ident.strip():
            raise ErreurCotes(f"{ou}.id : texte attendu")
        if ident in vus:
            raise ErreurCotes(f"{ou}.id : « {ident} » est en double")
        vus.add(ident)
        if c.get("type") not in TYPES:
            raise ErreurCotes(f"{ou}.type : {', '.join(TYPES)} attendu")
        for cle in ("libelle", "source", "materiau", "groupe_sommets"):
            if c.get(cle) is not None and not isinstance(c[cle], str):
                raise ErreurCotes(f"{ou}.{cle} : texte attendu")
        objets = _textes(c.get("objets", []), f"{ou}.objets")
        if c["type"] == "distance":
            if len(objets) not in (0, 2):
                raise ErreurCotes(f"{ou}.objets : une distance demande exactement deux objets")
            if c.get("materiau") or c.get("groupe_sommets"):
                raise ErreurCotes(f"{ou} : une distance va d'origine à origine, sans filtre")
        cotes.append({"id": ident, "libelle": c.get("libelle") or ident, "type": c["type"],
                      "valeur": _nombre(c.get("valeur"), f"{ou}.valeur"),
                      "tolerance": _nombre(c.get("tolerance"), f"{ou}.tolerance", zero=True),
                      "source": c.get("source", ""), "objets": objets,
                      "materiau": c.get("materiau"), "groupe_sommets": c.get("groupe_sommets")})
    return {"reglages": reglages, "sol": sol, "cotes": cotes}


def lire(chemin):
    try:
        with open(chemin, encoding="utf-8-sig") as f:
            return valider(json.load(f))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as e:
        raise ErreurCotes(f"{chemin} : {e}") from e


def vide():
    return valider({"version": 1})
