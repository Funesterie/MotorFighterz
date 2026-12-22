"""Interprétation des mesures, sans dépendance à Unreal.

La géométrie, les tracés, les tolérances et le verdict de base viennent du kit : ils ne sont pas redéfinis ici.
"""
import contextlib
import copy
import datetime
import io
import itertools
import json
import math
import os
from collections import namedtuple

from .kit import controle_temoin as ct

with open(os.path.join(os.path.dirname(__file__), "kit", "temoin_reference.json"), encoding="utf-8") as _flux:
    REFERENCE = json.load(_flux)

TOL_DISTANCE = 0.04                 # cm, protocole § 4
ORIGINE_DECALEE = [200, 300, 12]    # m Est, Nord, Haut, protocole étape 7
CONVERSION_JUSTE = (100, (0, 1, 2), (1, -1, 1))

CONFORME = "CONFORME"
NON_CONFORME = "NON CONFORME"
NEGATIF_REUSSI = "CONTRÔLE NÉGATIF RÉUSSI"
NEGATIF_RATE = "CONTRÔLE NÉGATIF RATÉ"
IMPOSSIBLE = "MESURE IMPOSSIBLE"
BILAN_OK = "CONTRÔLES AUTOMATIQUES RÉUSSIS"
BILAN_KO = "CAMPAGNE INCOMPLÈTE OU NON CONFORME"
VERDICTS_REUSSIS = (CONFORME, NEGATIF_REUSSI, BILAN_OK)

Phase = namedtuple("Phase", "titre asset erreur_attendue")
PHASES = {
    "import": Phase("1. Premier import", "/Game/_Controle/SM_GRE_TEMOIN", None),
    "reimport": Phase("2. Après réimport", "/Game/_Controle/SM_GRE_TEMOIN", None),
    "neg_echelle": Phase("3. Contrôle négatif d'échelle", "/Game/_Controle/Neg_Echelle/SM_GRE_TEMOIN",
                         ct.diagnostic(10000, (0, 1, 2), (1, -1, 1))),
    "neg_axe": Phase("4. Contrôle négatif d'axe", "/Game/_Controle/Neg_Axe/SM_GRE_TEMOIN",
                     ct.diagnostic(100, (1, 0, 2), (1, 1, 1))),
    "decalage": Phase("5. Acteur décalé (200 ; 300 ; 12 m)", "/Game/_Controle/SM_GRE_TEMOIN", None),
}
RUBRIQUES = ("Ancres", "Échelle et axes", "Miroir", "Normales", "Collisions", "Double conversion", "Conditions")


def decalage_cm(phase):
    return ct.conv(ORIGINE_DECALEE) if phase == "decalage" else [0, 0, 0]


def _det(a, b, c, d):
    return ct.dot(ct.sub(b, a), ct.cross(ct.sub(c, a), ct.sub(d, a)))


def _conversion(sommets):
    """Conversion simple du kit qui explique les sommets, ou None."""
    for k, perm, signes in ct.candidats():
        attendus = [ct.appliquer(k, perm, signes, p) for p in ct.SOMMETS]
        if ct.apparier(sommets, attendus, ct.TOL_SOMMET * max(1, k / 100)):
            return k, perm, signes
    return None


def _translation(sommets):
    """Décalage uniforme (cm) qui sépare des sommets par ailleurs justes de leur place, ou None."""
    attendus = [ct.conv(p) for p in ct.SOMMETS]
    ecart = [min(v[i] for v in sommets) - min(p[i] for p in attendus) for i in range(3)]
    if ct.apparier([ct.sub(v, ecart) for v in sommets], attendus, ct.TOL_SOMMET):
        return ecart
    return None


def _format(v):
    return "(" + " ; ".join("%.3f" % (x + 0.0) for x in v) + ")"


def _ancres(sommets):
    """Position mesurée des ancres. Le second résultat dit si leur identification est sûre."""
    conversion, translation = _conversion(sommets), None
    if conversion:
        cibles = {n: ct.appliquer(*conversion, p) for n, p in ct.ANCRES.items()}
    else:
        translation = _translation(sommets)
        cibles = {n: [a + b for a, b in zip(ct.conv(p), translation or [0, 0, 0])] for n, p in ct.ANCRES.items()}
    mesurees = {n: min(sommets, key=lambda v: math.dist(v, cible)) for n, cible in cibles.items()}
    return mesurees, conversion, translation


def _controler_ancres(m, decalage, note):
    mesurees, conversion, translation = _ancres(m["vertices"])
    attendues = {n: a["unreal_cm"] for n, a in REFERENCE["ancres"].items()}
    identifiees = bool(conversion or translation)
    for nom, attendu in attendues.items():
        ecart = max(abs(x - y) for x, y in zip(mesurees[nom], attendu))
        note("Ancres", "Ancre " + nom, ecart <= ct.TOL_SOMMET,
             "attendu %s, mesuré %s cm" % (_format(attendu), _format(mesurees[nom])))

    if not identifiees:
        for rubrique, nom in (("Échelle et axes", "Distances entre ancres"), ("Miroir", "Orientation du maillage"),
                              ("Miroir", "Orientation avec l'échelle de l'acteur")):
            note(rubrique, nom, None, "ancres non identifiables")
        return conversion, translation

    paires = list(itertools.combinations(attendues, 2))
    pire = max(abs(math.dist(mesurees[a], mesurees[b]) - math.dist(attendues[a], attendues[b])) for a, b in paires)
    note("Échelle et axes", "Distances entre ancres", pire <= TOL_DISTANCE, "écart maximal %.3f cm" % pire)
    dims = [[max(v[i] for v in s) - min(v[i] for v in s) for i in range(3)]
            for s in (m["vertices"], [ct.conv(p) for p in ct.SOMMETS])]
    note("Échelle et axes", "Dimensions de la boîte", max(map(abs, ct.sub(*dims))) <= 2 * ct.TOL_SOMMET,
         "attendu %s, mesuré %s cm" % (_format(dims[1]), _format(dims[0])))

    det, det_attendu = _det(*mesurees.values()), _det(*attendues.values())
    note("Miroir", "Orientation du maillage", det * det_attendu > 0,
         "déterminant %.4g cm³, signe attendu négatif" % det)
    det_monde = det * math.prod(m["acteur"]["scale"])
    note("Miroir", "Orientation avec l'échelle de l'acteur", det_monde * det_attendu > 0,
         "déterminant %.4g cm³, signe attendu négatif" % det_monde)
    return conversion, translation


def _controler_double_conversion(m, decalage, conversion, translation, note):
    if conversion:
        facteurs = [conversion[0] / 100 * abs(s) for s in m["acteur"]["scale"]]
        masque = conversion[0] != 100 and all(abs(f - 1) <= ct.TOL_ACTEUR for f in facteurs)
        note("Double conversion", "Facteur total maillage × acteur",
             all(abs(f - 1) <= ct.TOL_ACTEUR for f in facteurs) and not masque,
             "x%g ; x%g ; x%g%s" % (*facteurs, ", erreur d'import masquée par l'échelle de l'acteur" if masque else ""))
    else:
        note("Double conversion", "Facteur total maillage × acteur", None, "conversion non reconnue")
    if translation:
        detail = "les sommets sont décalés de %s cm" % _format(translation)
        if any(decalage) and math.dist(translation, decalage) <= TOL_DISTANCE:
            detail += " : décalage compté dans les sommets et dans l'acteur"
        note("Double conversion", "Origine du maillage", False, detail)
    elif conversion:
        note("Double conversion", "Origine du maillage", True, "aucun décalage dans les sommets")
    else:
        note("Double conversion", "Origine du maillage", None, "conversion non reconnue")


def _recentrer(m, decalage):
    """Ramène à l'origine une mesure faite sur l'acteur décalé, pour la donner telle quelle au contrôleur du kit."""
    m = copy.deepcopy(m)
    # Protocole § 5 : la position décalée est jugée à 0,01 cm, alors que le contrôleur juge l'acteur neutre à 0,0001.
    ecart = ct.sub(m["acteur"]["location"], decalage)
    m["acteur"]["location"] = [0 if abs(x) <= ct.TOL_SOMMET else x for x in ecart]
    for impacts in m["traces"].values():
        for impact in impacts.values():
            if impact:
                impact["point"] = ct.sub(impact["point"], decalage)
    return m


def _rubrique_kit(nom):
    if nom.startswith("Sommets"):
        return "Échelle et axes"
    if nom.startswith(("Triangles", "Normales", "Enroulement")):
        return "Normales"
    if nom.startswith(("Acteur", "Build Scale")):
        return "Double conversion"
    return "Collisions"


def analyser(m, phase):
    """Renvoie le verdict et les lignes de contrôle. ok vaut None quand le contrôle n'a pas pu être fait."""
    decalage = decalage_cm(phase)
    lignes = []

    def note(rubrique, nom, ok, detail=""):
        lignes.append({"rubrique": rubrique, "nom": nom, "ok": None if ok is None else bool(ok), "detail": detail})

    if not m["vertices"]:
        raise RuntimeError("Aucun sommet lu dans le maillage.")
    conversion, translation = _controler_ancres(m, decalage, note)
    _controler_double_conversion(m, decalage, conversion, translation, note)

    kit = ct.verifier(_recentrer(m, decalage) if any(decalage) else m)
    for nom, ok, detail in kit:
        if any(decalage) and nom.startswith("Acteur"):
            nom, detail = "Acteur en %s, rotation 0, échelle 1" % _format(decalage), str(m["acteur"])
        note(_rubrique_kit(nom), nom, ok, detail)
    if not any(nom == "Normales" for nom, _, _ in kit):
        note("Normales", "Normales", None, "non évaluées : les sommets ne sont pas à leur place")

    if any(decalage):
        attendu = [a + b for a, b in zip(REFERENCE["ancres"]["A"]["unreal_cm"], decalage)]
        acteur = m["acteur"]
        locale = [x * s for x, s in zip(_ancres(m["vertices"])[0]["A"], acteur["scale"])]
        monde = [x + y for x, y in zip(locale, acteur["location"])]
        droit = max(map(abs, acteur["rotation"])) <= ct.TOL_ACTEUR
        note("Double conversion", "Ancre A dans le monde",
             max(map(abs, ct.sub(monde, attendu))) <= ct.TOL_SOMMET if droit else None,
             "attendu %s, calculé %s cm" % (_format(attendu), _format(monde)) if droit else "acteur tourné")

    note("Conditions", "Aucun autre objet sur les tracés", not m["obstacles"], ", ".join(m["obstacles"]))
    note("Conditions", "Aucun paquet marqué modifié pendant la mesure", not m["paquets_modifies"],
         ", ".join(m["paquets_modifies"]))

    attendue = PHASES[phase].erreur_attendue
    if attendue:
        obtenue = next(detail for nom, ok, detail in kit if nom.startswith("Sommets"))
        conditions = all(l["ok"] for l in lignes if l["rubrique"] == "Conditions")
        verdict = NEGATIF_REUSSI if obtenue == attendue and conditions else NEGATIF_RATE
    else:
        verdict = CONFORME if all(l["ok"] for l in lignes) else NON_CONFORME
    return {"verdict": verdict, "lignes": lignes, "moteur": m["moteur"], "importeur": m["importeur"],
            "erreur_attendue": attendue}


def autotest():
    """Autotest du contrôleur du kit : (réussi, texte)."""
    sortie = io.StringIO()
    with contextlib.redirect_stdout(sortie):
        reussi = ct.autotest()
    return reussi, sortie.getvalue()


def bilan(resultats):
    """Applique le critère d'acceptation du protocole (§ 5) aux derniers résultats de chaque phase."""
    criteres = [{"nom": "Autotest du contrôleur", "ok": autotest()[0], "detail": ""}]
    date = lambda r: datetime.datetime.fromisoformat(r["date"])
    premier = resultats.get("import")
    for cle, phase in PHASES.items():
        r = resultats.get(cle)
        ok, detail = False, "pas encore mesuré"
        if r:
            ok, detail = r["verdict"] in VERDICTS_REUSSIS, "%s, le %s" % (r["verdict"], r["date"])
            if premier and date(r) < date(premier):
                ok, detail = False, detail + ", antérieur au premier import : à refaire"
        criteres.append({"nom": phase.titre, "ok": ok, "detail": detail})
    for champ, nom in (("moteur", "Même version d'Unreal partout"), ("importeur", "Même importeur partout")):
        valeurs = sorted({r[champ] for r in resultats.values() if champ in r})
        criteres.append({"nom": nom, "ok": len(valeurs) == 1 and valeurs != ["non relevé"],
                         "detail": ", ".join(valeurs) or "aucune mesure"})
    return {"verdict": BILAN_OK if all(c["ok"] for c in criteres) else BILAN_KO, "criteres": criteres}
