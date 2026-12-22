"""Contrôle d'une scène Blender en lecture seule.

Aucun opérateur Blender, aucune affectation sur une donnée du fichier : on lit l'état évalué,
et les maillages temporaires d'évaluation sont libérés aussitôt.
"""
import fnmatch

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

from . import cotes as mod_cotes
from . import geometrie, rapport

GEOMETRIE = {"MESH", "CURVE", "SURFACE", "FONT", "META"}
ECHELLE = GEOMETRIE | {"EMPTY"}
POINTS_BAS = 32
POINTS_CONTACT = 200


def _correspond(nom, motifs):
    return any(fnmatch.fnmatchcase(nom, m) for m in motifs)


class _Forme:
    """Maillage évalué, copié en numpy, en coordonnées locales."""

    def __init__(self, ob):
        me = ob.to_mesh()
        try:
            n = len(me.vertices) if me else 0
            self.P = np.empty(n * 3, np.float32)
            self.T, self.mat = np.empty((0, 3), np.int32), np.empty(0, np.int32)
            if me:
                me.vertices.foreach_get("co", self.P)
                me.calc_loop_triangles()
                t = len(me.loop_triangles)
                self.T, self.mat = np.empty(t * 3, np.int32), np.empty(t, np.int32)
                me.loop_triangles.foreach_get("vertices", self.T)
                me.loop_triangles.foreach_get("material_index", self.mat)
                self.T = self.T.reshape(-1, 3)
            self.P = self.P.reshape(-1, 3).astype(float)
        finally:
            ob.to_mesh_clear()
        self.fini = bool(np.isfinite(self.P).all())


class _Element:
    """Un objet réel ou une instance, placé dans le monde."""

    def __init__(self, nom, source, instanceur, matrice, forme, cle):
        self.nom, self.source, self.instanceur = nom, source, instanceur
        self.M, self.forme, self.cle = matrice, forme, cle
        self.miroir = np.linalg.det(matrice[:3, :3]) < 0
        self._bvh = None
        W = self.monde()
        self.fini = forme.fini and bool(np.isfinite(W).all())
        self.bas, self.haut = (W.min(0), W.max(0)) if len(W) and self.fini else (None, None)

    @property
    def mesurable(self):
        return self.bas is not None

    def monde(self):
        return self.forme.P @ self.M[:3, :3].T + self.M[:3, 3]

    def bvh(self):
        if self._bvh is None:
            self._bvh = BVHTree.FromPolygons(self.monde().tolist(), self.forme.T.tolist(), all_triangles=True)
        return self._bvh


class Controle:
    def __init__(self, contexte, config):
        self.scene = contexte.scene
        self.config = config
        self.reglages = config["reglages"]
        self.constats, self.mesures = [], []
        self.graphe = contexte.evaluated_depsgraph_get()
        self.elements, self.reels = [], {}
        self._collecter()

    def noter(self, controle, gravite, message, objet="", **valeurs):
        self.constats.append({"controle": controle, "gravite": gravite, "objet": objet,
                              "message": message, "valeurs": valeurs})

    # --- lecture de la scène ---------------------------------------------------------------

    def _collecter(self):
        formes, vus = {}, set()
        for inst in self.graphe.object_instances:
            ob = inst.object
            source = ob.original.name
            M = np.array(inst.matrix_world, float)
            if not inst.is_instance:
                self.reels[source] = M
                if not inst.show_self:
                    continue
            vus.add(source)
            if ob.type not in GEOMETRIE or ob.data is None:
                continue
            cle = ob.data.as_pointer()
            if cle not in formes:
                formes[cle] = _Forme(ob)
            instanceur = inst.parent.original.name if inst.is_instance and inst.parent else None
            # Blender expose aussi le maillage d'une courbe ou d'un texte comme une instance de lui-même.
            if instanceur == source and inst.parent.type != "MESH" and any(
                    e.source == source and not e.instanceur and np.allclose(e.M, M)
                    and np.array_equal(e.forme.P, formes[cle].P) for e in self.elements[-2:]):
                continue
            nom = f"{source} (instance de {instanceur})" if instanceur else source
            self.elements.append(_Element(nom, source, instanceur, M, formes[cle], cle))
        caches = sorted(o.name for o in self.scene.objects
                        if o.type in GEOMETRIE and o.name not in vus and o.name not in self.reels)
        edition = sorted(o.name for o in self.scene.objects if o.mode == "EDIT")
        for controle in ("normales", "sol"):
            if caches:
                self.noter(controle, "non_verifie", f"{len(caches)} objet(s) masqué(s) ou exclu(s), non évalués",
                           objets=caches)
            if edition:
                self.noter(controle, "non_verifie", "Objet(s) en mode Édition : les dernières retouches peuvent "
                           "manquer, repasse en mode Objet", objets=edition)
            infinis = sorted({e.nom for e in self.elements if not e.fini})
            if infinis:
                self.noter(controle, "erreur", "Coordonnées non finies (NaN ou infini)", objets=infinis)
            if not self.elements:
                self.noter(controle, "non_verifie", "Aucune géométrie visible à contrôler")

    # --- contrôles --------------------------------------------------------------------------

    def unites(self):
        for sc in bpy.data.scenes:
            u = sc.unit_settings
            autre = sc != self.scene
            if abs(u.scale_length - 1.0) > 1e-6:
                self.noter("unites", "avertissement" if autre else "erreur",
                           f"1 unité vaut {u.scale_length:g} m au lieu de 1 m", sc.name, echelle=u.scale_length)
            if u.system != "METRIC":
                self.noter("unites", "avertissement", f"Système d'unités « {u.system} » au lieu de METRIC", sc.name)

    def echelles(self):
        tol = self.reglages["echelle"]
        for ob in self.scene.objects:
            if ob.type not in ECHELLE:
                continue
            if ob.type == "EMPTY" and not (ob.children or ob.instance_collection):
                continue
            locale = [a * b for a, b in zip(ob.scale, ob.delta_scale)]
            M = self.reels.get(ob.name)
            monde = None if M is None else np.linalg.norm(M[:3, :3], axis=0).tolist()
            val = {"locale": [round(x, 6) for x in locale],
                   "monde": monde and [round(x, 6) for x in monde]}
            if min(abs(x) for x in locale + (monde or [])) < 1e-9:
                self.noter("echelles", "erreur", "Échelle nulle : l'objet est aplati", ob.name, **val)
            elif any(abs(x - 1) > tol for x in locale):
                nature = "négative (miroir)" if min(locale) < 0 else (
                    "uniforme" if max(locale) - min(locale) <= tol else "non uniforme")
                self.noter("echelles", "avertissement",
                           f"Échelle non appliquée, {nature} : " + " × ".join(f"{x:.4g}" for x in locale),
                           ob.name, **val)
            elif monde and any(abs(x - 1) > tol for x in monde):
                self.noter("echelles", "avertissement", "Échelle héritée d'un parent ou d'une contrainte : "
                           + " × ".join(f"{x:.4g}" for x in monde), ob.name, **val)

    def normales(self):
        messages = {
            "inverse": ("erreur", "volume(s) fermé(s) retourné(s) vers l'intérieur"),
            "incoherent": ("erreur", "partie(s) avec des faces voisines d'orientation opposée"),
            "incoherent_soude": ("avertissement", "partie(s) non soudée(s) avec des faces voisines opposées"),
            "probablement_inverse": ("avertissement", "volume(s) ouvert(s) dessous, probablement retourné(s)"),
            "nappe_vers_le_bas": ("avertissement", "surface(s) à plat tournée(s) vers le bas"),
        }
        faits, indetermines = {}, []
        for e in self.elements:
            if not e.mesurable or not len(e.forme.T):
                continue
            # Le verdict d'un maillage partagé ne change qu'avec la direction de sa verticale.
            z = e.M[2, :3] / (np.linalg.norm(e.M[2, :3]) or 1)
            cle = (e.cle, e.miroir, *np.round(z, 2))
            if cle in faits:
                continue
            faits[cle] = True
            T = e.forme.T[:, ::-1] if e.miroir else e.forme.T
            groupes = {}
            for ilot in geometrie.orientation(e.monde(), T):
                etat = ilot["etat"]
                if etat == "incoherent" and ilot["soude"]:
                    etat = "incoherent_soude"
                groupes.setdefault(etat, []).append(ilot)
            for etat, (gravite, message) in messages.items():
                ilots = groupes.get(etat)
                if ilots:
                    ilots.sort(key=lambda i: -i["aire"])
                    self.noter("normales", gravite, f"{len(ilots)} {message}", e.nom, etat=etat,
                               centres=[[round(float(x), 3) for x in i["centre"]] for i in ilots[:5]],
                               aretes=sum(i["aretes_incoherentes"] for i in ilots))
            if "indetermine" in groupes:
                indetermines.append({"objet": e.nom, "parties": len(groupes["indetermine"])})
        if indetermines:
            self.noter("normales", "non_verifie", f"{len(indetermines)} objet(s) ont des surfaces ouvertes dont "
                       "le bon côté ne se déduit pas", objets=indetermines)

    def _touche(self, a, b):
        """Vrai si un sommet de l'un est à portée de contact de la surface de l'autre, ou s'ils se croisent."""
        d = self.reglages["contact_objets"]
        for x, y in ((a, b), (b, a)):
            if not len(y.forme.T):
                continue
            W = x.monde()
            W = W[((W >= y.bas - d) & (W <= y.haut + d)).all(1)]
            if len(W) > POINTS_CONTACT:
                W = W[np.linspace(0, len(W) - 1, POINTS_CONTACT).astype(int)]
            if any(y.bvh().find_nearest(Vector(p), d)[0] is not None for p in W.tolist()):
                return True
        return bool(len(a.forme.T) and len(b.forme.T) and a.bvh().overlap(b.bvh()))

    def sol(self):
        limite = self.reglages["distance_origine"]
        mesurables = [e for e in self.elements if e.mesurable]
        for e in mesurables:
            loin = float(max(np.abs(e.bas).max(), np.abs(e.haut).max()))
            if loin > limite:
                self.noter("sol", "avertissement", f"Coordonnée à {loin:.0f} m de l'origine : la précision "
                           "32 bits se dégrade", e.nom, coordonnee=loin)

        motifs = self.config["sol"]["objets"]
        sols = [e for e in mesurables if len(e.forme.T) and _correspond(e.source, motifs)]
        for m in motifs:
            if not any(_correspond(e.source, [m]) for e in sols):
                self.noter("sol", "non_verifie", f"Aucun sol visible ne correspond à « {m} »")
        if not sols:
            if not motifs:
                grands = sorted((e for e in mesurables if len(e.forme.T)),
                                key=lambda e: -float(np.prod((e.haut - e.bas)[:2])))
                self.noter("sol", "non_verifie", "Sol non déclaré : renseigne sol.objets dans le fichier de cotes",
                           candidats=[e.nom for e in grands[:5]])
            return
        P, T, n = [], [], 0
        for e in sols:
            P.append(e.monde())
            T.append(e.forme.T + n)
            n += len(e.forme.P)
        arbre = BVHTree.FromPolygons(np.concatenate(P).tolist(), np.concatenate(T).tolist(), all_triangles=True)

        def ecart(p):
            """Hauteur signée au-dessus de la surface de sol la plus proche sur la verticale, ou None."""
            choix = []
            for s in (-1, 1):
                z = arbre.ray_cast(Vector((p[0], p[1], p[2] - s * 1e-3)), Vector((0, 0, s)))[0]
                if z is not None:
                    choix.append(p[2] - z.z)
            return min(choix, key=abs) if choix else None

        tol = self.reglages["contact_sol"]
        deja = {id(e) for e in sols}
        portes, flottants, dehors = list(sols), [], []
        for e in mesurables:
            if id(e) in deja or _correspond(e.source, self.config["sol"]["ignorer"]):
                continue
            W = e.monde()
            bas = W[W[:, 2] <= e.bas[2] + 0.05]
            bas = bas[np.linspace(0, len(bas) - 1, min(len(bas), POINTS_BAS)).astype(int)]
            ecarts = [x for x in map(ecart, bas.tolist()) if x is not None]
            if not ecarts:
                dehors.append(e)
                continue
            mini = min(ecarts)
            sommet = ecart(W[W[:, 2].argmax()].tolist())
            if mini > tol:
                flottants.append((e, mini))
            else:
                portes.append(e)
                if max(ecarts) < -tol and sommet is not None and sommet < -tol:
                    self.noter("sol", "avertissement", f"Entièrement enterré, sommet à {-sommet:.2f} m sous le sol",
                               e.nom, ecart=round(sommet, 3))
        if dehors:
            self.noter("sol", "non_verifie", f"{len(dehors)} objet(s) hors de l'emprise du sol déclaré",
                       objets=[e.nom for e in dehors])

        # Un balcon ou une fenêtre est en l'air mais tenu : on propage l'appui de proche en proche.
        # Le sol lui-même est exclu de la propagation, son contact vient d'être mesuré.
        file = [e for e in portes if id(e) not in deja]
        d = self.reglages["contact_objets"]
        while file and flottants:
            e = file.pop()
            bas = np.array([f.bas for f, _ in flottants])
            haut = np.array([f.haut for f, _ in flottants])
            proches = ((bas <= e.haut + d) & (haut >= e.bas - d)).all(1)
            tenus = {i for i in np.flatnonzero(proches) if self._touche(e, flottants[i][0])}
            file += [flottants[i][0] for i in tenus]
            flottants = [f for i, f in enumerate(flottants) if i not in tenus]
        for e, h in sorted(flottants, key=lambda x: -x[1]):
            self.noter("sol", "avertissement", f"À {h:.2f} m au-dessus du sol, sans appui trouvé", e.nom,
                       ecart=round(h, 3))

    # --- cotes ------------------------------------------------------------------------------

    def _points(self, cote):
        """Points monde sélectionnés par une cote, ou un texte expliquant pourquoi c'est impossible."""
        choisis, morceaux = [], []
        for motif in cote["objets"]:
            trouves = [e for e in self.elements if e.mesurable
                       and (_correspond(e.instanceur, [motif]) if e.instanceur else _correspond(e.source, [motif]))]
            if not trouves:
                return f"aucun objet visible ne correspond à « {motif} »", []
            choisis += [e for e in trouves if e not in choisis]
        for e in choisis:
            garde = np.ones(len(e.forme.P), bool)
            if cote["materiau"] or cote["groupe_sommets"]:
                if e.instanceur:
                    return "les filtres matériau et groupe de sommets ne s'appliquent pas aux instances", []
                ob = bpy.data.objects[e.source].evaluated_get(self.graphe)
                if cote["materiau"]:
                    slots = [i for i, s in enumerate(ob.material_slots)
                             if s.material and _correspond(s.material.name, [cote["materiau"]])]
                    m = np.zeros(len(garde), bool)
                    m[e.forme.T[np.isin(e.forme.mat, slots)].reshape(-1)] = True
                    garde &= m
                if cote["groupe_sommets"]:
                    garde &= self._groupe(ob, cote["groupe_sommets"], len(garde))
            morceaux.append(e.monde()[garde])
        W = np.concatenate(morceaux)
        return (W if len(W) else "le filtre ne retient aucun sommet"), [e.nom for e in choisis]

    @staticmethod
    def _groupe(ob, nom, n):
        res = np.zeros(n, bool)
        g = ob.vertex_groups.get(nom)
        if g is None:
            return res
        me = ob.to_mesh()
        try:
            for v in me.vertices:
                res[v.index] = any(x.group == g.index and x.weight > 0 for x in v.groups)
        finally:
            ob.to_mesh_clear()
        return res

    def _mesurer(self, cote):
        if not cote["objets"]:
            return "objets à renseigner dans le fichier de cotes", []
        if cote["type"] == "distance":
            for nom in cote["objets"]:
                if nom not in self.reels:
                    return f"objet « {nom} » absent ou masqué", []
            a, b = (self.reels[nom][:3, 3] for nom in cote["objets"])
            return float(np.linalg.norm(a - b)), cote["objets"]
        W, noms = self._points(cote)
        if isinstance(W, str):
            return W, []
        t = cote["type"]
        if t in ("longueur", "largeur"):
            return geometrie.rectangle(W[:, :2])[t == "largeur"], noms
        if t == "diametre":
            return geometrie.diametre(W[:, :2]), noms
        return float(np.ptp(W[:, {"etendue_x": 0, "etendue_y": 1}.get(t, 2)])), noms

    def cotes(self):
        if not self.config["cotes"]:
            self.noter("cotes", "non_verifie", "Aucune cote de référence fournie")
        for c in self.config["cotes"]:
            valeur, noms = self._mesurer(c)
            ligne = {**{k: c[k] for k in ("id", "libelle", "type", "valeur", "tolerance", "source")},
                     "mesure": None, "ecart": None, "objets": noms}
            if isinstance(valeur, str):
                ligne["statut"] = "non_verifie"
                self.noter("cotes", "non_verifie", valeur, c["libelle"], id=c["id"])
            else:
                delta = valeur - c["valeur"]
                # 1e-6 m absorbe l'arrondi 32 bits quand l'écart tombe pile sur la tolérance.
                ok = abs(delta) <= c["tolerance"] + 1e-6
                ligne.update(mesure=round(valeur, 4), ecart=round(delta, 4), statut="conforme" if ok else "ecart")
                if not ok:
                    self.noter("cotes", "erreur", f"{valeur:.3f} m mesurés pour {c['valeur']:g} m "
                               f"(écart {delta:+.3f} m, tolérance {c['tolerance']:g} m)", c["libelle"], id=c["id"])
            self.mesures.append(ligne)

    def lancer(self):
        for nom in rapport.CONTROLES:
            getattr(self, nom)()
        return {
            "outil": "controle_echelle", "version": 1,
            "blender": bpy.app.version_string, "fichier": bpy.data.filepath, "scene": self.scene.name,
            "verdict": rapport.statut(self.constats),
            "controles": {n: rapport.statut([c for c in self.constats if c["controle"] == n])
                          for n in rapport.CONTROLES},
            "nombre_objets": len(self.scene.objects), "nombre_elements": len(self.elements),
            "reglages": self.reglages, "mesures": self.mesures, "constats": self.constats,
        }


def controler(contexte, config=None):
    return Controle(contexte, config or mod_cotes.vide()).lancer()


def lister(contexte, motif):
    """Noms et dimensions hors tout des objets visibles, pour remplir le fichier de cotes."""
    c = Controle(contexte, mod_cotes.vide())
    motif = motif.casefold()
    motif = motif if any(x in motif for x in "*?[") else f"*{motif}*"
    return [(e.nom, (e.haut - e.bas).round(3).tolist()) for e in c.elements
            if e.mesurable and fnmatch.fnmatchcase(e.nom.casefold(), motif)]
