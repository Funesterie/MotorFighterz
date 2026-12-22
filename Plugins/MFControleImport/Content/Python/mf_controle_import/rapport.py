"""Mise en forme des rapports en Markdown."""
from .analyse import PHASES, RUBRIQUES

ETATS = {True: "OK", False: "KO", None: "NON ÉVALUÉ"}


def _cellule(texte):
    return str(texte).replace("|", "\\|").replace("\n", " ")


def phase(resultat):
    r = resultat
    texte = ["# Contrôle d'import : " + PHASES[r["phase"]].titre, "", "**%s**" % r["verdict"], "",
             "- Asset : `%s`" % r["asset"], "- Date : " + r["date"]]
    if "erreur" in r:
        return "\n".join(texte + ["", "La mesure s'est arrêtée : " + r["erreur"], "", "```", r["trace"].rstrip(), "```", ""])
    texte += ["- Unreal : " + r["moteur"], "- Données d'import : " + r["importeur"]]
    if r["erreur_attendue"]:
        texte += ["", "Cette copie est volontairement fausse. Des lignes KO sont normales. Le contrôle est réussi "
                  "seulement si l'erreur trouvée est « %s »." % r["erreur_attendue"]]
    texte += ["", "| Rubrique | Résultat |", "|---|---|"]
    for rubrique in RUBRIQUES:
        etats = [l["ok"] for l in r["lignes"] if l["rubrique"] == rubrique]
        texte.append("| %s | %s |" % (rubrique, ETATS[False if False in etats else None if None in etats else True]))
    texte += ["", "## Détail", "", "| Rubrique | Contrôle | Résultat | Mesure |", "|---|---|---|---|"]
    for rubrique in RUBRIQUES:
        for ligne in r["lignes"]:
            if ligne["rubrique"] == rubrique:
                texte.append("| %s | %s | %s | %s |" % (rubrique, _cellule(ligne["nom"]), ETATS[ligne["ok"]],
                                                       _cellule(ligne["detail"])))
    return "\n".join(texte) + "\n"


def bilan(synthese):
    texte = ["# Bilan du contrôle Blender vers Unreal", "", "**%s**" % synthese["verdict"], "",
             "| Critère | Résultat | Détail |", "|---|---|---|"]
    texte += ["| %s | %s | %s |" % (_cellule(c["nom"]), ETATS[c["ok"]], _cellule(c["detail"]))
              for c in synthese["criteres"]]
    texte += ["", "## À confirmer à la main", "",
              "- [ ] Le réimport a bien été fait entre les phases 1 et 2. Le plugin ne peut pas le prouver.",
              "- [ ] Les faces extérieures sont visibles avec un matériau simple face.",
              "- [ ] Les versions, l'importeur et les options d'import sont notés.", ""]
    return "\n".join(texte)
