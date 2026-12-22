#!/usr/bin/env python3
"""Fiches de releve de Grenoble a l'echelle 1:1 : batiments, facades, hauteurs, niveaux du sol et rues, en metres.

Chaque valeur porte son statut ("mesure", "estime" ou "inconnu"), sa source et sa methode. Le module ne modele rien,
n'elargit rien et ne deduit jamais un acces moto d'une seule source : voir RELEVES.md.

Usage :
  python releves_grenoble.py grenette-quais                 # telecharge puis ecrit releves/grenette-quais/
  python releves_grenoble.py grenette-quais --hors-ligne    # rejoue le cache, sans reseau

Donnees : BD TOPO et LiDAR HD (IGN, Licence Ouverte 2.0) ; (c) contributeurs OpenStreetMap (ODbL).
"""
import argparse, csv, datetime, json, math, sys, time, unicodedata, urllib.error, urllib.parse, urllib.request
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np
import shapely
from shapely.geometry import LineString, MultiPolygon, Point, Polygon
from shapely.ops import polygonize

import build_grenoble as bg      # origine, projection Lambert-93 et hauteur par defaut du jeu

ICI = Path(__file__).resolve().parent
AGENT = {"User-Agent": "MotorFighterz-releves/1.0"}
WFS = "https://data.geopf.fr/wfs/ows"
WMS = "https://data.geopf.fr/wms-r/wms"
OVERPASS = "https://overpass-api.de/api/interpreter"
OSM_API = "https://api.openstreetmap.org/api/0.6/map"
COUCHE_LIDAR = "IGNF_LIDAR-HD_%s_ELEVATION.ELEVATIONGRIDCOVERAGE.LAMB93"
PAGE = 1000              # entites par page WFS
PAS_LIDAR = 0.5          # maille native des MNT et MNS LiDAR HD
MAX_PIXELS = 5000        # limite du service : 5010

PORTEE_FACADE = 40.0     # distance maximale entre une facade et l'axe de sa voie
LONGUEUR_MIN = 1.0       # en dessous : decrochement, compte a part
TOLERANCE_MUR = 0.15     # deux emprises plus proches que ca sont mitoyennes
ANGLE_FACADE = 15.0      # un pan qui tourne moins que ca prolonge la meme facade
PAS_PROFIL = 5.0         # une coupe de rue tous les 5 m
DEMI_COUPE = 60.0        # portee d'une coupe de chaque cote de l'axe
ECART_HAUTEUR = 3.0      # LiDAR et BD TOPO en desaccord au-dela : a verifier
DISPERSION_MAX = 3.0     # bord de toit trop irregulier au-dela : a verifier

SRC_TOPO, SRC_LIDAR, SRC_OSM, SRC_JEU = "IGN BD TOPO V3", "IGN LiDAR HD", "OpenStreetMap", "regle build_grenoble.py"
ALTI_MESUREE = {"Corrélation", "Photogrammétrie", "Lidar HD"}


def valeur(v, statut, source, methode, precision=None, unite="m", **plus):
    if v is None:
        statut = "inconnu"
    elif unite == "m":
        v = round(float(v), 2)
    return {"valeur": v, "unite": unite, "statut": statut, "source": source, "methode": methode,
            "precision_m": precision, **plus}


def normaliser(nom):
    s = unicodedata.normalize("NFKD", nom or "").encode("ascii", "ignore").decode().lower()
    return " ".join(s.replace("-", " ").replace("'", " ").split())


# ---------------------------------------------------------------- telechargement

def telecharger(url, donnees=None, essais=4, delai=180):
    for k in range(essais):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, donnees, AGENT), timeout=delai) as r:
                return r.read()
        except (urllib.error.URLError, OSError) as e:
            code = getattr(e, "code", 0)
            if k == essais - 1 or (400 <= code < 500 and code != 429):
                raise
            time.sleep(2 ** (k + 1))


def emprise_l93(lonlat):
    """Emprise Lambert-93 calee sur la maille LiDAR."""
    o, s, e, n = lonlat
    x, y = bg.L93.transform([o, e, e, o], [s, s, n, n])
    return (math.floor(min(x)), math.floor(min(y)), math.ceil(max(x)), math.ceil(max(y)))


def telecharger_wfs(couche, emprise):
    entites = []
    while True:
        q = {"SERVICE": "WFS", "VERSION": "2.0.0", "REQUEST": "GetFeature", "TYPENAMES": couche, "SRSNAME": "EPSG:2154",
             "OUTPUTFORMAT": "application/json", "COUNT": PAGE, "STARTINDEX": len(entites), "SORTBY": "cleabs",
             "BBOX": ",".join(map(str, emprise)) + ",EPSG:2154"}
        d = json.loads(telecharger(WFS + "?" + urllib.parse.urlencode(q)))
        entites += d["features"]
        if not d["features"] or len(entites) >= d["numberMatched"]:
            if len(entites) != d["numberMatched"]:
                raise RuntimeError(f"{couche} : {len(entites)} entites recues sur {d['numberMatched']}")
            return entites


def telecharger_lidar(produit, emprise):
    x0, y0, x1, y1 = emprise
    w, h = round((x1 - x0) / PAS_LIDAR), round((y1 - y0) / PAS_LIDAR)
    if max(w, h) > MAX_PIXELS:
        raise ValueError(f"secteur trop grand : {x1 - x0} x {y1 - y0} m (2500 m au plus de cote)")
    q = {"SERVICE": "WMS", "VERSION": "1.3.0", "REQUEST": "GetMap", "LAYERS": COUCHE_LIDAR % produit, "STYLES": "normal",
         "CRS": "EPSG:2154", "BBOX": ",".join(map(str, emprise)), "WIDTH": w, "HEIGHT": h, "FORMAT": "image/x-bil;bits=32"}
    brut = telecharger(WMS + "?" + urllib.parse.urlencode(q))
    if len(brut) != w * h * 4:
        raise RuntimeError(f"LiDAR {produit} : reponse inattendue ({brut[:200]!r})")
    return np.frombuffer(brut, "<f4").reshape(h, w)


def telecharger_osm(lonlat):
    o, s, e, n = lonlat
    b = f"({s},{o},{n},{e})"
    q = f'[out:xml][timeout:90];(way["building"]{b};relation["building"]{b};way["highway"]{b};);(._;>;);out body;'
    try:
        return OVERPASS, telecharger(OVERPASS, urllib.parse.urlencode({"data": q}).encode(), essais=2)
    except (urllib.error.URLError, OSError) as err:
        print("Overpass indisponible, repli sur l'API OpenStreetMap :", err, file=sys.stderr)
        return OSM_API, telecharger(f"{OSM_API}?bbox={o},{s},{e},{n}")


def charger(secteur, cache, hors_ligne=False):
    """Donnees brutes du secteur, lues dans le cache ou telechargees. Le cache ne sert que pour la meme emprise."""
    cache = Path(cache)
    meta_f = cache / "meta.json"
    lonlat = secteur["emprise_lonlat"]
    meta = json.loads(meta_f.read_text("utf-8")) if meta_f.exists() else None
    if not meta or meta["emprise_lonlat"] != lonlat:
        if hors_ligne:
            raise FileNotFoundError(f"pas de cache pour cette emprise dans {cache}")
        cache.mkdir(parents=True, exist_ok=True)
        meta_f.unlink(missing_ok=True)
        emprise = emprise_l93(lonlat)
        for nom, couche in (("batiments", "BDTOPO_V3:batiment"), ("routes", "BDTOPO_V3:troncon_de_route")):
            (cache / (nom + ".json")).write_text(json.dumps(telecharger_wfs(couche, emprise)), "utf-8")
        for produit in ("MNT", "MNS"):
            np.save(cache / (produit.lower() + ".npy"), telecharger_lidar(produit, emprise))
        service, osm = telecharger_osm(lonlat)
        (cache / "osm.xml").write_bytes(osm)
        meta = {"emprise_lonlat": lonlat, "emprise_l93": emprise, "telecharge_le": datetime.date.today().isoformat(),
                "service_osm": service}
        meta_f.write_text(json.dumps(meta), "utf-8")      # en dernier : un cache interrompu n'est jamais relu
    osm_bat, osm_voies = lire_osm((cache / "osm.xml").read_bytes())
    return {"meta": meta, "batiments": json.loads((cache / "batiments.json").read_text("utf-8")),
            "routes": json.loads((cache / "routes.json").read_text("utf-8")),
            "mnt": Grille(np.load(cache / "mnt.npy"), meta["emprise_l93"]),
            "mns": Grille(np.load(cache / "mns.npy"), meta["emprise_l93"]),
            "osm_batiments": osm_bat, "osm_voies": osm_voies}


def lire_osm(xml):
    """(batiments, voies) : listes de (identifiant, geometrie Lambert-93, etiquettes)."""
    racine = ET.fromstring(xml)
    tags = lambda el: {t.get("k"): t.get("v") for t in el.findall("tag")}
    ids, lon, lat = [], [], []
    for n in racine.iter("node"):
        ids.append(n.get("id")); lon.append(float(n.get("lon"))); lat.append(float(n.get("lat")))
    xy = dict(zip(ids, zip(*bg.L93.transform(lon, lat)))) if ids else {}
    lignes, batiments, voies = {}, [], []
    for w in racine.iter("way"):
        pts = [xy[n.get("ref")] for n in w.findall("nd") if n.get("ref") in xy]
        if len(pts) < 2:
            continue
        lignes[w.get("id")] = pts
        t = tags(w)
        if "building" in t and len(pts) >= 4 and pts[0] == pts[-1]:
            batiments.append(("way/" + w.get("id"), shapely.make_valid(Polygon(pts)), t))
        elif "highway" in t and t.get("area") != "yes":
            voies.append(("way/" + w.get("id"), LineString(pts), t))
    for r in racine.iter("relation"):
        t = tags(r)
        if "building" not in t:
            continue
        parts = {}
        for role in ("outer", "inner"):
            mm = [lignes[m.get("ref")] for m in r.findall("member")
                  if m.get("type") == "way" and m.get("role") == role and m.get("ref") in lignes]
            parts[role] = shapely.union_all(list(polygonize(shapely.union_all([LineString(p) for p in mm]))) if mm else [])
        g = parts["outer"].difference(parts["inner"])
        if not g.is_empty:
            batiments.append(("relation/" + r.get("id"), g, t))
    return batiments, voies


# ---------------------------------------------------------------- grille LiDAR

class Grille:
    """Raster Lambert-93, premiere ligne au nord ; les trous (-9999) deviennent NaN."""
    def __init__(self, z, emprise):
        self.z = np.where(z < -1000, np.nan, z).astype(float)
        self.x0, self.y0, self.x1, self.y1 = emprise
        self.pas = (self.x1 - self.x0) / z.shape[1]

    def dans(self, g):
        """Valeurs des pixels dont le centre est dans la geometrie."""
        if g.is_empty:
            return np.zeros(0)
        a, b, c, d = g.bounds
        i0, i1 = max(int((a - self.x0) / self.pas), 0), min(int((c - self.x0) / self.pas) + 1, self.z.shape[1])
        j0, j1 = max(int((self.y1 - d) / self.pas), 0), min(int((self.y1 - b) / self.pas) + 1, self.z.shape[0])
        if i1 <= i0 or j1 <= j0:
            return np.zeros(0)
        x, y = np.meshgrid(self.x0 + (np.arange(i0, i1) + .5) * self.pas, self.y1 - (np.arange(j0, j1) + .5) * self.pas)
        v = self.z[j0:j1, i0:i1][shapely.contains_xy(g, x, y)]
        return v[np.isfinite(v)]

    def en(self, x, y):
        """Altitude bilineaire en un point, None hors donnees."""
        fx, fy = (x - self.x0) / self.pas - .5, (self.y1 - y) / self.pas - .5
        i, j = math.floor(fx), math.floor(fy)
        if not (0 <= i < self.z.shape[1] - 1 and 0 <= j < self.z.shape[0] - 1):
            return None
        u, v = fx - i, fy - j
        q = self.z[j:j + 2, i:i + 2]
        r = float((q * np.array([[(1 - u) * (1 - v), u * (1 - v)], [(1 - u) * v, u * v]])).sum())
        return r if math.isfinite(r) else None


# ---------------------------------------------------------------- facades

def cap(a, b):
    return math.degrees(math.atan2(b[1] - a[1], b[0] - a[0]))


def ecart_angle(a, b):
    return abs((a - b + 180) % 360 - 180)


def pans_libres(poly, voisins):
    """Pans exterieurs non mitoyens [(depart, arrivee)], batiment a gauche du sens de parcours, et longueur mitoyenne."""
    pts = list(shapely.geometry.polygon.orient(poly.simplify(0.25), 1.0).exterior.coords)
    murs = shapely.buffer(voisins, TOLERANCE_MUR) if voisins is not None and not voisins.is_empty else None
    pans, mitoyen = [], 0.0
    for a, b in zip(pts, pts[1:]):
        a, b = a[:2], b[:2]
        seg = LineString([a, b])
        if seg.length < 1e-6:
            continue
        libre = seg if murs is None else seg.difference(murs)
        longueur = 0.0
        for p in getattr(libre, "geoms", [libre]):
            if p.is_empty or p.length < 0.05:
                continue
            s, t = sorted((seg.project(Point(p.coords[0])), seg.project(Point(p.coords[-1]))))
            # La tolerance de mitoyennete rogne les extremites : on les rend au pan.
            s = 0.0 if s < 2 * TOLERANCE_MUR else s
            t = seg.length if seg.length - t < 2 * TOLERANCE_MUR else t
            pans.append((seg.interpolate(s).coords[0], seg.interpolate(t).coords[0]))
            longueur += t - s
        mitoyen += max(seg.length - longueur, 0.0)
    return pans, mitoyen


def voie_en_face(a, b, axes, arbre, emprises, arbre_emprises):
    """Nom de la voie la plus proche vue depuis le pan, sans batiment entre les deux ; None pour une cour."""
    m = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
    d = math.dist(a, b)
    n = ((b[1] - a[1]) / d, -(b[0] - a[0]) / d)              # batiment a gauche : l'exterieur est a droite
    depart = Point(m[0] + n[0] * 0.3, m[1] + n[1] * 0.3)
    vus = []
    for k in arbre.query(depart.buffer(PORTEE_FACADE)):
        p = shapely.shortest_line(depart, axes[k][1])
        q = p.coords[-1]
        dist = p.length
        if dist > PORTEE_FACADE or (dist > 1e-6 and ((q[0] - depart.x) * n[0] + (q[1] - depart.y) * n[1]) / dist < 0.3):
            continue
        vus.append((dist, k, p))
    for dist, k, p in sorted(vus, key=lambda v: v[:2]):
        if not any(emprises[i].intersection(p).length > 0.2 for i in arbre_emprises.query(p)):
            return axes[k][0]
    return None


def regrouper(pans):
    """Reunit les pans consecutifs qui donnent sur la meme voie et tournent peu : [(voie, points)]."""
    suites = []
    for voie, a, b in pans:
        if suites:
            v, pts = suites[-1]
            if v == voie and math.dist(pts[-1], a) < 0.05 and ecart_angle(cap(pts[-2], pts[-1]), cap(a, b)) < ANGLE_FACADE:
                pts.append(b)
                continue
        suites.append((voie, [a, b]))
    if len(suites) > 1:                                      # le point de depart du contour est arbitraire
        (v0, p0), (v1, p1) = suites[0], suites[-1]
        if v0 == v1 and math.dist(p1[-1], p0[0]) < 0.05 and ecart_angle(cap(p1[-2], p1[-1]), cap(p0[0], p0[1])) < ANGLE_FACADE:
            suites[0] = (v0, p1 + p0[1:])
            suites.pop()
    return suites


def longueur(pts):
    return sum(math.dist(a, b) for a, b in zip(pts, pts[1:]))


def local(p):
    """Repere du jeu en metres : origine place Victor-Hugo, x = est, y = nord (Blender)."""
    return [round(p[0] - bg.E0, 2), round(p[1] - bg.N0, 2)]


# ---------------------------------------------------------------- batiments

def statut_alti(p):
    return "mesure" if p.get("methode_d_acquisition_altimetrique") in ALTI_MESUREE else "estime"


def precision_ign(v):
    return None if v is None or v >= 9999 else v             # 9999 : "pas de Z" dans la BD TOPO


def hauteur_topo(p):
    methode = "hauteur a la gouttiere, " + (p.get("methode_d_acquisition_altimetrique") or "methode inconnue")
    return valeur(p.get("hauteur"), statut_alti(p), SRC_TOPO, methode, precision_ign(p.get("precision_altimetrique")))


def trouver_osm(poly, rnb, osm, arbre):
    """Batiment OSM de meme identifiant RNB, sinon celui dont l'emprise se confond avec la notre."""
    meilleur = None
    for k in arbre.query(poly, predicate="intersects"):
        ident, g, t = osm[k]
        commun = g.intersection(poly).area
        iou = commun / g.union(poly).area
        memes = set((t.get("ref:FR:RNB") or "").replace("/", ";").split(";")) & rnb - {""}
        if memes and commun > 0.3 * min(g.area, poly.area):
            iou += 1.0
        if iou > 0.6 and (meilleur is None or iou > meilleur[0]):
            meilleur = (iou, ident, t)
    return meilleur[1:] if meilleur else None


def relever_batiment(cle, p, poly, voisins, libre_de_bati, axes, arbre_axes, emprises, arbre_emprises, mnt, mns, osm_info):
    prec_xy = precision_ign(p.get("precision_planimetrique"))
    meth_xy = p.get("methode_d_acquisition_planimetrique") or "methode inconnue"
    pans, mitoyen = pans_libres(poly, voisins)
    suites = regrouper([(voie_en_face(a, b, axes, arbre_axes, emprises, arbre_emprises), a, b) for a, b in pans])

    sol = mnt.dans(libre_de_bati(poly.buffer(2.5).difference(poly.buffer(0.5))))
    toit = mns.dans(poly.buffer(-1.0))
    h_topo = hauteur_topo(p)
    a_verifier = []

    sol_v = {}
    for nom, f in (("bas", np.min), ("median", np.median), ("haut", np.max)):
        if len(sol) >= 8:
            sol_v[nom] = valeur(f(sol), "mesure", SRC_LIDAR, "MNT 0,5 m, bande de 0,5 a 2,5 m autour du batiment")
        else:
            z = p.get({"bas": "altitude_minimale_sol", "haut": "altitude_maximale_sol"}.get(nom))
            sol_v[nom] = valeur(z, statut_alti(p), SRC_TOPO, "altitude du sol BD TOPO",
                                precision_ign(p.get("precision_altimetrique")))
    if len(sol) < 8:
        a_verifier.append("sol sans LiDAR : altitude BD TOPO, a ne pas melanger avec les altitudes LiDAR voisines")
    if len(toit) >= 8 and len(sol) >= 8:
        base = float(np.median(sol))
        h_haut = valeur(np.percentile(toit, 98) - base, "mesure", SRC_LIDAR, "98e centile du MNS sur l'emprise - sol median")
        h_med = valeur(np.median(toit) - base, "mesure", SRC_LIDAR, "mediane du MNS sur l'emprise - sol median")
        if h_med["valeur"] < 2.0:
            a_verifier.append("le LiDAR ne voit presque pas de volume ici : demoli, construit apres le vol ou souterrain")
        if h_topo["valeur"] is not None and not (h_med["valeur"] - ECART_HAUTEUR <= h_topo["valeur"] <= h_haut["valeur"] + ECART_HAUTEUR):
            a_verifier.append(f"hauteur BD TOPO {h_topo['valeur']} m hors de la plage LiDAR "
                              f"{h_med['valeur']} a {h_haut['valeur']} m (+/- {ECART_HAUTEUR:g} m)")
    elif h_topo["valeur"] is not None:
        h_haut, h_med = valeur(None, "inconnu", SRC_LIDAR, "trop peu de points"), h_topo
    else:
        c = poly.centroid
        defaut = bg.building_height(None, p.get("nombre_d_etages"), None, poly.area, c.x - bg.E0, c.y - bg.N0, cle)
        h_haut, h_med = valeur(None, "inconnu", SRC_LIDAR, "trop peu de points"), \
            valeur(defaut, "estime", SRC_JEU, "hauteur par defaut du generateur, a remplacer")

    facades, petits = [], 0.0
    for voie, pts in suites:
        long = longueur(pts)
        if long < LONGUEUR_MIN:
            petits += long
            continue
        ligne = LineString(pts)
        dedans = ligne.buffer(2.0).intersection(poly).difference(ligne.buffer(0.5))
        bord = mns.dans(dedans)
        pied = mnt.dans(libre_de_bati(ligne.buffer(2.5, cap_style="flat").difference(poly.buffer(0.5))))
        f = {"voie": voie, "longueur": valeur(long, "mesure", SRC_TOPO, "emprise au sol, " + meth_xy, prec_xy),
             "cap_deg": round(cap(pts[0], pts[-1]) % 360, 1), "points_local": [local(q) for q in pts]}
        methode = "bord de toit (MNS, 0,5 a 2 m en retrait) - pied de facade (MNT)"
        if len(bord) >= 8 and len(pied) >= 4:
            disp = float(np.subtract(*np.percentile(bord, [75, 25])))
            f["sol_pied"] = valeur(np.median(pied), "mesure", SRC_LIDAR, "MNT 0,5 m devant la facade")
            f["hauteur"] = valeur(np.median(bord) - np.median(pied), "mesure", SRC_LIDAR, methode, dispersion_m=round(disp, 2))
            h = f["hauteur"]["valeur"]
            f["a_verifier"] = disp > DISPERSION_MAX or h < 2.0 or h < 0.5 * (h_med["valeur"] or 0)
        else:
            f["sol_pied"] = valeur(None, "inconnu", SRC_LIDAR, "trop peu de points devant la facade")
            f["hauteur"] = {**h_topo, "dispersion_m": None}
            f["a_verifier"] = True
        facades.append(f)

    etages = valeur(p.get("nombre_d_etages"), "estime", SRC_TOPO, "attribut declaratif", unite="niveaux")
    osm = None
    if osm_info:
        ident, t = osm_info
        garde = ("name", "building", "building:levels", "height", "roof:shape", "roof:levels", "roof:colour", "roof:material",
                 "building:colour", "building:material", "start_date")
        osm = {"id": ident, "statut": "estime", "source": SRC_OSM, "etiquettes": {k: t[k] for k in garde if k in t}}
    return {"id": cle, "rnb": p.get("identifiants_rnb") or None, "nature": p.get("nature"), "usage": p.get("usage_1"),
            "emprise": {"surface_m2": round(poly.area, 1), "statut": "mesure", "source": SRC_TOPO, "methode": meth_xy,
                        "precision_m": prec_xy,
                        "contour_local": [local(q) for q in poly.exterior.coords],
                        "cours_local": [[local(q) for q in r.coords] for r in poly.interiors]},
            "sol": sol_v, "hauteur_mediane": h_med, "hauteur_haut": h_haut, "hauteur_bdtopo": h_topo,
            "etages": etages, "facades": facades, "mur_mitoyen_m": round(mitoyen, 2),
            "decrochements_m": round(petits, 2), "osm": osm, "a_verifier": a_verifier}


# ---------------------------------------------------------------- rues

VOIES_MOTEUR = {"motorway", "trunk", "primary", "secondary", "tertiary", "unclassified", "residential", "living_street",
                "motorway_link", "trunk_link", "primary_link", "secondary_link", "tertiary_link"}
VOIES_SANS_MOTEUR = {"pedestrian", "footway", "path", "cycleway", "steps", "corridor", "bridleway", "busway"}
OUI, NON = {"yes", "designated", "permissive"}, {"no", "private", "destination", "delivery", "customers", "permit",
                                                "agricultural", "forestry", "emergency"}


def acces_osm(t):
    """True, False ou None (indetermine) pour une moto, d'apres les etiquettes OSM."""
    for k in ("motorcycle", "motor_vehicle", "vehicle", "access"):
        if t.get(k) in NON:
            return False
        if t.get(k) in OUI and k != "access":
            return True
    if t.get("highway") in VOIES_MOTEUR:
        return True
    return False if t.get("highway") in VOIES_SANS_MOTEUR else None


def acces_ign(p):
    a = p.get("acces_vehicule_leger")
    if a == "Libre":
        return None if p.get("prive") or p.get("reserve_aux_bus") or p.get("nature_de_la_restriction") else True
    return False if a in ("Restreint aux ayants droit", "Physiquement impossible") else None


def verdict_acces(ign, osm):
    if ign is True and osm is True:
        return "ouvert selon IGN et OSM"
    if ign is False and osm is False:
        return "non ouvert selon IGN et OSM"
    return "incertain"


def apparier_voie(ligne, nom, osm, arbre):
    """Voies OSM qui suivent le troncon, en privilegiant le meme nom puis la chaussee plutot que le trottoir."""
    votes = Counter()
    n = max(int(ligne.length / PAS_PROFIL), 1)
    for k in range(n):
        s = (k + .5) * ligne.length / n
        pt = ligne.interpolate(s)
        a, b = ligne.interpolate(max(s - 1, 0)), ligne.interpolate(min(s + 1, ligne.length))
        c = cap((a.x, a.y), (b.x, b.y))
        choix = []
        for i in arbre.query(pt.buffer(8.0)):
            _, g, t = osm[i]
            d = g.distance(pt)
            r = g.project(pt)
            u, v = g.interpolate(max(r - 1, 0)), g.interpolate(min(r + 1, g.length))
            e = ecart_angle(c, cap((u.x, u.y), (v.x, v.y)))
            if d <= 8.0 and min(e, 180 - e) < 25:
                choix.append((normaliser(t.get("name")) != normaliser(nom),
                              t["highway"] in VOIES_SANS_MOTEUR - {"pedestrian"}, d, i))
        votes[min(choix)[3] if choix else None] += 1
    return votes


def coupe(ligne, s, murs, arbre):
    """Distance de l'axe a la premiere facade a gauche et a droite, None si rien ou si l'axe est sous un batiment."""
    pt = ligne.interpolate(s)
    a, b = ligne.interpolate(max(s - 1, 0)), ligne.interpolate(min(s + 1, ligne.length))
    d = math.dist((a.x, a.y), (b.x, b.y))
    n = (-(b.y - a.y) / d, (b.x - a.x) / d)
    if any(murs[i].contains(pt) for i in arbre.query(pt)):
        return None, None
    res = []
    for signe in (1, -1):
        rayon = LineString([pt, (pt.x + signe * n[0] * DEMI_COUPE, pt.y + signe * n[1] * DEMI_COUPE)])
        ds = [pt.distance(rayon.intersection(murs[i])) for i in arbre.query(rayon, predicate="intersects")]
        res.append(min(ds) if ds else None)
    return tuple(res)


def relever_rue(f, nom, murs, arbre_murs, mnt, osm, arbre_osm):
    p = f["properties"]
    ligne = LineString([c[:2] for c in f["geometry"]["coordinates"]])
    precision = precision_ign(p.get("precision_planimetrique"))
    au_sol = str(p.get("position_par_rapport_au_sol")) == "0"
    profil, largeurs = [], []
    n = max(round(ligne.length / PAS_PROFIL), 1)
    for k in range(n + 1):
        s = k * ligne.length / n
        pt = ligne.interpolate(s)
        z = mnt.en(pt.x, pt.y) if au_sol else None
        g, d = coupe(ligne, s, murs, arbre_murs)
        w = g + d if g is not None and d is not None else None
        largeurs += [w] if w is not None else []
        r = lambda v: None if v is None else round(v, 2)
        profil.append({"abscisse_m": r(s), "point_local": local((pt.x, pt.y)), "altitude_m": r(z),
                       "facade_gauche_m": r(g), "facade_droite_m": r(d), "entre_facades_m": r(w)})
    votes = apparier_voie(ligne, nom, osm, arbre_osm)
    avis = {acces_osm(osm[i][2]) if i is not None else None for i in votes}
    a_osm = avis.pop() if len(avis) == 1 else None
    a_ign = acces_ign(p)
    cles = ("name", "highway", "access", "motor_vehicle", "motorcycle", "bicycle", "oneway", "maxspeed", "surface", "width", "lanes")
    src_w = "distance entre emprises BD TOPO perpendiculairement a l'axe, %d coupes sur %d" % (len(largeurs), n + 1)
    return {
        "id": p["cleabs"], "voie": nom, "nature": p.get("nature"),
        "longueur": valeur(ligne.length, "mesure", SRC_TOPO, p.get("methode_d_acquisition_planimetrique") or "inconnue", precision),
        "chaussee": valeur(p.get("largeur_de_chaussee"), "estime", SRC_TOPO, "attribut largeur_de_chaussee, arrondi au metre"),
        "entre_facades_min": valeur(min(largeurs) if largeurs else None, "mesure", SRC_TOPO, src_w, precision),
        "entre_facades_mediane": valeur(float(np.median(largeurs)) if largeurs else None, "mesure", SRC_TOPO, src_w, precision),
        "profil": {"altitude": {"statut": "mesure" if au_sol else "inconnu", "source": SRC_LIDAR,
                                "methode": "MNT 0,5 m sur l'axe" if au_sol else "pont ou tunnel : le MNT ne donne pas la chaussee"},
                   "points": profil},
        "acces_moto": {"verdict": verdict_acces(a_ign, a_osm),
                       "ign": {"acces_vehicule_leger": p.get("acces_vehicule_leger"), "sens": p.get("sens_de_circulation"),
                               "restriction": p.get("nature_de_la_restriction"), "prive": p.get("prive"),
                               "reserve_aux_bus": p.get("reserve_aux_bus")},
                       "osm": [{"id": osm[i][0], "points_apparies": c, "etiquettes": {k: osm[i][2][k] for k in cles if k in osm[i][2]}}
                               for i, c in votes.most_common() if i is not None]}}


# ---------------------------------------------------------------- fiche

def nom_voie(p):
    for k in ("nom_voie_ban_gauche", "nom_voie_ban_droite", "nom_collaboratif_gauche", "nom_collaboratif_droite"):
        if p.get(k):
            return p[k]
    return None


def relever(ident, secteur, d):
    voulues = {normaliser(v): v for v in secteur["voies"]}
    entites = []
    for f in d["batiments"]:
        for k, g in enumerate(bg.polygons_of(shapely.force_2d(shapely.geometry.shape(f["geometry"])))):
            g = g if g.is_valid else shapely.make_valid(g)
            entites += [(f["properties"]["cleabs"] + (f"#{k}" if k else ""), f["properties"], q) for q in bg.polygons_of(g)]
    emprises = [e[2] for e in entites]
    arbre = shapely.STRtree(emprises)
    axes = [(nom_voie(f["properties"]), LineString([c[:2] for c in f["geometry"]["coordinates"]]))
            for f in d["routes"] if nom_voie(f["properties"])]
    arbre_axes = shapely.STRtree([a[1] for a in axes])
    osm_b, osm_v = d["osm_batiments"], d["osm_voies"]
    arbre_b, arbre_v = shapely.STRtree([o[1] for o in osm_b]), shapely.STRtree([o[1] for o in osm_v])

    trouvees = {normaliser(a[0]) for a in axes}
    absentes = [v for k, v in voulues.items() if k not in trouvees]
    if absentes:
        raise ValueError("voies introuvables dans la BD TOPO : " + ", ".join(absentes))

    def libre_de_bati(g):
        pres = [emprises[i] for i in arbre.query(g, predicate="intersects")]
        return g.difference(shapely.buffer(shapely.union_all(pres), 0.5)) if pres else g

    # Candidats : a portee d'une voie du secteur. On garde ceux qui ont vraiment une facade dessus.
    zone = shapely.union_all([a[1] for a in axes if normaliser(a[0]) in voulues]).buffer(PORTEE_FACADE)
    batiments = []
    for k in sorted(arbre.query(zone, predicate="intersects"), key=lambda i: entites[i][0]):
        cle, p, poly = entites[k]
        voisins = shapely.union_all([emprises[i] for i in arbre.query(poly.buffer(1.0), predicate="intersects") if i != k])
        rnb = set((p.get("identifiants_rnb") or "").replace("/", ";").split(";"))
        b = relever_batiment(cle, p, poly, voisins, libre_de_bati, axes, arbre_axes, emprises, arbre, d["mnt"], d["mns"],
                             trouver_osm(poly, rnb, osm_b, arbre_b))
        if any(normaliser(f["voie"]) in voulues for f in b["facades"] if f["voie"]):
            batiments.append(b)
    rues = [relever_rue(f, nom_voie(f["properties"]), emprises, arbre, d["mnt"], osm_v, arbre_v)
            for f in d["routes"] if normaliser(nom_voie(f["properties"])) in voulues]
    ordre = list(voulues)
    rues.sort(key=lambda r: (ordre.index(normaliser(r["voie"])), r["id"]))
    return {"format": 1, "secteur": ident, "titre": secteur["titre"], "voies": secteur["voies"],
            "donnees_telechargees_le": d["meta"]["telecharge_le"], "service_osm": d["meta"]["service_osm"],
            "repere": {"unite": "m", "echelle": "1:1", "origine_lonlat": [bg.ORIGIN_LON, bg.ORIGIN_LAT],
                       "origine_lambert93": [round(bg.E0, 3), round(bg.N0, 3)], "x": "est", "y": "nord (Unreal : -y)",
                       "altitudes": "NGF-IGN69, non decalees"},
            "licences": {SRC_TOPO: "Licence Ouverte 2.0", SRC_LIDAR: "Licence Ouverte 2.0",
                         SRC_OSM: "ODbL 1.0, (c) contributeurs OpenStreetMap"},
            "batiments": batiments, "rues": rues}


# ---------------------------------------------------------------- ecriture

def cellules(prefixe, v):
    return {prefixe + "_m": v["valeur"], prefixe + "_statut": v["statut"], prefixe + "_source": v["source"]}


def ecrire_csv(chemin, lignes):
    if not lignes:
        chemin.write_text("", "utf-8")
        return
    with chemin.open("w", encoding="utf-8-sig", newline="") as f:      # BOM : accents corrects dans Excel
        w = csv.DictWriter(f, list(lignes[0]), delimiter=";", lineterminator="\n")
        w.writeheader()
        w.writerows(lignes)


def fiche_md(r):
    voulues = {normaliser(v) for v in r["voies"]}
    m = lambda v: "inconnu" if v["valeur"] is None else f"{v['valeur']:.2f}".replace(".", ",") + (" (est.)" if v["statut"] == "estime" else "")
    bats, fac = r["batiments"], [f for b in r["batiments"] for f in b["facades"]]
    face = [f for f in fac if normaliser(f["voie"]) in voulues]
    compte = lambda vs: Counter(v["statut"] for v in vs)
    c = compte([f["hauteur"] for f in face])
    lignes = [
        f"# Relevé : {r['titre']}", "",
        f"Données téléchargées le {r['donnees_telechargees_le']}. Échelle 1:1, mètres, altitudes NGF. "
        "Fichier produit par `releves_grenoble.py`, à ne pas corriger à la main.", "",
        f"- {len(bats)} bâtiments bordent le trajet, avec {len(face)} façades sur ses voies.",
        f"- Hauteurs de ces façades : {c['mesure']} mesurées, {c['estime']} estimées, {c['inconnu']} inconnues.",
        f"- {sum(bool(b['a_verifier']) for b in bats)} bâtiments et {sum(f['a_verifier'] for f in face)} façades à vérifier avant de modeler.",
        "- Toutes les altitudes du tableau des rues et des façades viennent du LiDAR HD. Celles des tronçons BD TOPO ne sont pas utilisées : "
        "elles s'en écartent par endroits de plus d'un mètre, et les mélanger créerait de fausses pentes.",
        "- Les emprises IGN sont annoncées à 3 m près en position. Les longueurs et largeurs viennent de ces emprises.", "",
        "## Rues", "",
        "L'accès n'est « ouvert » que si IGN et OSM le disent tous les deux. « Incertain » veut dire : ne pas ouvrir à la moto sans vérification.", "",
        "Les largeurs entre façades ne valent que là où une coupe touche un bâtiment des deux côtés : « 3/17 » veut dire 3 coupes sur 17.", "",
        "| Voie | Tronçon | Longueur | Entre façades, min | Entre façades, médiane | Coupes | Chaussée | Altitudes LiDAR | Accès moto |",
        "|---|---|---|---|---|---|---|---|---|"]
    for s in r["rues"]:
        z = [q["altitude_m"] for q in s["profil"]["points"] if q["altitude_m"] is not None]
        w = sum(q["entre_facades_m"] is not None for q in s["profil"]["points"])
        alt = f"{min(z):.2f} à {max(z):.2f}".replace(".", ",") if z else "inconnu"
        lignes.append(f"| {s['voie']} | {s['id'][-8:]} | {m(s['longueur'])} | {m(s['entre_facades_min'])} | {m(s['entre_facades_mediane'])} "
                      f"| {w}/{len(s['profil']['points'])} | {m(s['chaussee'])} | {alt} | {s['acces_moto']['verdict']} |")
    for nom in r["voies"]:
        ici = [(b, f) for b in bats for f in b["facades"] if normaliser(f["voie"]) == normaliser(nom)]
        lignes += ["", f"## Façades : {nom}", ""]
        if not ici:
            lignes.append("Aucune façade relevée.")
            continue
        lignes += ["| Bâtiment | Longueur | Hauteur | Sol au pied | À vérifier |", "|---|---|---|---|---|"]
        for b, f in sorted(ici, key=lambda t: (t[1]["points_local"][0], t[0]["id"])):
            nom_b = ((b["osm"] or {}).get("etiquettes") or {}).get("name")
            lignes.append(f"| {b['id'][-8:]}{' ' + nom_b.replace('|', '/') if nom_b else ''} | {m(f['longueur'])} | {m(f['hauteur'])} "
                          f"| {m(f['sol_pied'])} | {'oui' if f['a_verifier'] or b['a_verifier'] else ''} |")
    alertes = [(b["id"][-8:], a) for b in bats for a in b["a_verifier"]]
    if alertes:
        lignes += ["", "## Bâtiments à vérifier", ""] + [f"- {i} : {a}" for i, a in alertes]
    lignes += ["", "Sources : IGN BD TOPO V3 et LiDAR HD (Licence Ouverte 2.0) ; © contributeurs OpenStreetMap (ODbL 1.0)."]
    return "\n".join(lignes) + "\n"


def plan_svg(r):
    """Plan de controle : facades du trajet colorees selon leur hauteur, a verifier en rouge."""
    voulues = {normaliser(v) for v in r["voies"]}
    pts = [q for b in r["batiments"] for q in b["emprise"]["contour_local"]] + \
          [q["point_local"] for s in r["rues"] for q in s["profil"]["points"]]
    if not pts:
        return '<svg xmlns="http://www.w3.org/2000/svg"/>\n'
    x0, y0 = np.min(pts, 0) - 10
    x1, y1 = np.max(pts, 0) + 10
    xy = lambda q: f"{q[0] - x0:.1f},{y1 - q[1]:.1f}"
    couleur = {"ouvert selon IGN et OSM": "#1a7f37", "non ouvert selon IGN et OSM": "#6e7781", "incertain": "#bf6900"}
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {x1 - x0:.0f} {y1 - y0 + 34:.0f}" width="1200" font-family="sans-serif" font-size="7">',
         '<rect width="100%" height="100%" fill="#fff"/>']
    for b in r["batiments"]:
        anneaux = [b["emprise"]["contour_local"]] + b["emprise"]["cours_local"]
        o.append('<path fill="#e6e1d8" fill-rule="evenodd" d="' + " ".join("M" + " L".join(map(xy, a)) + "Z" for a in anneaux) + '"/>')
    for s in r["rues"]:
        o.append(f'<polyline fill="none" stroke-width="1.6" stroke="{couleur[s["acces_moto"]["verdict"]]}" points="'
                 + " ".join(xy(q["point_local"]) for q in s["profil"]["points"]) + '"/>')
    for b in r["batiments"]:
        for f in b["facades"]:
            if normaliser(f["voie"]) in voulues:
                c = "#cf222e" if f["a_verifier"] or b["a_verifier"] else "#0969da"
                o.append(f'<polyline fill="none" stroke-width="1.4" stroke="{c}" points="' + " ".join(map(xy, f["points_local"])) + '"/>')
    y = y1 - y0
    legende = [("#0969da", "façade relevée"), ("#cf222e", "façade à vérifier"), ("#1a7f37", "accès moto ouvert (IGN et OSM)"),
               ("#bf6900", "accès incertain"), ("#6e7781", "accès non ouvert")]
    for k, (c, t) in enumerate(legende):
        x, yy = 10 + (k % 3) * 135, y + 6 + (k // 3) * 12
        o.append(f'<path d="M{x} {yy}h12" stroke="{c}" stroke-width="2"/><text x="{x + 16}" y="{yy + 2.5}">{t}</text>')
    o.append(f'<path d="M{x1 - x0 - 70:.0f} {y + 22:.0f}h50" stroke="#000"/><text x="{x1 - x0 - 58:.0f}" y="{y + 19:.0f}">50 m</text></svg>')
    return "\n".join(o) + "\n"


def ecrire(r, dossier):
    dossier = Path(dossier)
    dossier.mkdir(parents=True, exist_ok=True)
    (dossier / "releve.json").write_text(json.dumps(r, ensure_ascii=False, separators=(",", ":")) + "\n", "utf-8")
    ecrire_csv(dossier / "batiments.csv", [{
        "id": b["id"], "nom_osm": ((b["osm"] or {}).get("etiquettes") or {}).get("name"), "surface_m2": b["emprise"]["surface_m2"],
        **cellules("sol_median", b["sol"]["median"]), **cellules("hauteur_mediane", b["hauteur_mediane"]),
        **cellules("hauteur_haut", b["hauteur_haut"]), **cellules("hauteur_bdtopo", b["hauteur_bdtopo"]),
        "etages_declares": b["etages"]["valeur"], "a_verifier": " / ".join(b["a_verifier"])} for b in r["batiments"]])
    ecrire_csv(dossier / "facades.csv", [{
        "batiment": b["id"], "facade": k, "voie": f["voie"] or "(cour ou arriere)", **cellules("longueur", f["longueur"]),
        "longueur_precision_position_m": f["longueur"]["precision_m"], **cellules("hauteur", f["hauteur"]),
        "hauteur_dispersion_m": f["hauteur"]["dispersion_m"], **cellules("sol_pied", f["sol_pied"]), "cap_deg": f["cap_deg"],
        "x1": f["points_local"][0][0], "y1": f["points_local"][0][1], "x2": f["points_local"][-1][0], "y2": f["points_local"][-1][1],
        "a_verifier": "oui" if f["a_verifier"] else ""} for b in r["batiments"] for k, f in enumerate(b["facades"])])
    ecrire_csv(dossier / "coupes_rues.csv", [{
        "troncon": s["id"], "voie": s["voie"], **{k: v for k, v in q.items() if k != "point_local"}, "x": q["point_local"][0], "y": q["point_local"][1],
        "altitude_statut": "inconnu" if q["altitude_m"] is None else "mesure", "altitude_source": SRC_LIDAR,
        "largeurs_statut": "inconnu" if q["entre_facades_m"] is None else "mesure", "largeurs_source": SRC_TOPO,
        "acces_moto": s["acces_moto"]["verdict"]} for s in r["rues"] for q in s["profil"]["points"]])
    (dossier / "README.md").write_text(fiche_md(r), "utf-8")
    (dossier / "plan.svg").write_text(plan_svg(r), "utf-8")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("secteur")
    ap.add_argument("--secteurs", type=Path, default=ICI / "secteurs.json")
    ap.add_argument("--cache", type=Path, default=ICI / "cache" / "releves")
    ap.add_argument("--out", type=Path, default=ICI / "releves")
    ap.add_argument("--hors-ligne", action="store_true", help="n'utiliser que le cache")
    a = ap.parse_args(argv)
    secteurs = json.loads(a.secteurs.read_text("utf-8"))
    if a.secteur not in secteurs:
        ap.error("secteur inconnu ; disponibles : " + ", ".join(secteurs))
    s = secteurs[a.secteur]
    r = relever(a.secteur, s, charger(s, a.cache / a.secteur, a.hors_ligne))
    ecrire(r, a.out / a.secteur)
    print(f"{len(r['batiments'])} batiments, {sum(len(b['facades']) for b in r['batiments'])} facades, "
          f"{len(r['rues'])} troncons -> {a.out / a.secteur}")


if __name__ == "__main__":
    main()
