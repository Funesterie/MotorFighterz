#!/usr/bin/env python3
"""Lieux de Grenoble pour NOSSEN : vraies concessions moto, stations-service et lieux connus (courses de taxi),
plus, pour les livraisons de sucre et de tisane, des commerces IMAGINAIRES poses dans de vraies rues et l'hotel de police.

Ecrit Content/NossenData/Grenoble/grenoble_lieux.json, lu par AMFGrenobleMap a cote de grenoble.mfgeo.
Chaque lieu est cale sur la route la plus proche de la carte du jeu (memes routes et meme relief que
build_grenoble.py) : un point sur la chaussee, tourne pour que le lieu soit a droite (on roule a droite),
et un point sur le trottoir pour le stand, hors des batiments.

Positions : Overture Maps Foundation, theme places, release 2026-12-16.0 (relevees le 17/12/2026) ;
marques des concessions verifiees sur les sites des reseaux et des annuaires le meme jour.
Routes, batiments : (c) contributeurs OpenStreetMap (ODbL), via Overture. Relief : Copernicus DEM GLO-30.

Usage :
  python build_grenoble_lieux.py --cache cache --out ../../Content/NossenData/Grenoble/grenoble_lieux.json
"""
import argparse, json, math, os, sys

import numpy as np
import pyarrow.parquet as pq
import shapely
from shapely.geometry import box, LineString, Point

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_grenoble as bg

# ---------------------------------------------------------------- lieux (metres est, nord depuis place Victor-Hugo)

# Concessions de marque : nom de l'enseigne, marque, adresse, position Overture.
DEALERS = [
    ("yamaha-menduni", "Team Yamaha Menduni", "Yamaha", "9 rue Jules Flandrin, Grenoble", 1707, -81),
    ("suzuki-motolabo", "Moto Labo", "Suzuki", "2 rue de Bretagne, Échirolles", -701, -3403),
    ("triumph-grenoble", "Triumph Grenoble", "Triumph", "2 bis rue de Bretagne, Échirolles", -701, -3394),
    ("honda-altitude", "Honda Grenoble · Altitude Moto", "Honda", "99 avenue du Général de Gaulle, Seyssins", -2278, -3225),
    ("kawasaki-altitudek", "Altitude-K Kawasaki Grenoble", "Kawasaki", "99 avenue du Général de Gaulle, Seyssins", -2276, -3263),
    ("ktm-universalride", "Universal Ride", "KTM", "37 boulevard Paul Langevin, Fontaine", -3268, -71),
    ("ducati-grenoble", "Ducati Grenoble", "Ducati", "22 avenue Gabriel Péri, Saint-Martin-d'Hères", 2110, -79),
    ("bmw-motospeeder", "Moto Speeder", "BMW Motorrad", "41 rue du Pré Ruffier, Saint-Martin-d'Hères", 2484, -2130),
]

# Boutiques du jeu posees dans de vrais lieux : le garage au depart, les pieces chez Dafy Moto (Fontaine).
SHOPS = [
    ("garage", "garage-38", "Garage 38", "", "boulevard Gambetta, au départ", -99, -70),
    ("parts", "dafy-fontaine", "Dafy Moto", "", "19 boulevard Paul Langevin, Fontaine", -3019, -294),
]

# Stations-service ouvertes dans la zone de la carte (doublons d'Overture fusionnes).
STATIONS = [
    ("esso-vercors", "Esso Grenoble Vercors", "Esso", "23-27 boulevard Joseph Vallier, Grenoble", -952, -1042),
    ("eni-rhin-danube", "Enilive Grenoble Rhin et Danube", "Eni", "32 avenue Rhin et Danube, Grenoble", -1465, -1169),
    ("total-relais-drac", "TotalEnergies Relais du Drac", "TotalEnergies", "115 avenue de la République, Seyssinet-Pariset", -2078, -1533),
    ("intermarche-seyssins", "Intermarché Seyssins", "Intermarché", "112 rue de la Liberté, Seyssins", -2096, -3278),
    ("carrefour-grand-place", "Carrefour Grand'Place", "Carrefour", "Grand'Place, Échirolles", 112, -3376),
    ("esso-murier", "Esso Express Saint-Martin-d'Hères Murier", "Esso", "46 rue du Pré Ruffier, Saint-Martin-d'Hères", 2489, -2188),
    ("eni-eybens", "Enilive Eybens Jaurès Sud", "Eni", "40 avenue Jean Jaurès, Eybens", 1604, -2858),
    ("esso-belledonne", "Esso Grenoble Belledonne", "Esso", "117 rue de Stalingrad, Grenoble", 58, -1993),
    ("eni-perrot", "Enilive Grenoble Perrot", "Eni", "5 avenue Jean Perrot, Grenoble", 807, -676),
    ("esso-chartreuse", "Esso Grenoble Chartreuse", "Esso", "3 avenue Maréchal Randon, Grenoble", 1202, 1232),
    ("total-la-tronche", "TotalEnergies La Tronche", "TotalEnergies", "avenue de Verdun, La Tronche", 2000, 782),
    ("total-sablons", "TotalEnergies Les Sablons", "TotalEnergies", "passage Ricou, La Tronche", 2238, 926),
]

# Ou prendre et deposer les clients du taxi.
TAXI = [
    ("gare", "Gare de Grenoble", -782, 247),
    ("victor-hugo", "Place Victor-Hugo", 0, 0),
    ("grenette", "Place Grenette", 237, 212),
    ("saint-andre", "Place Saint-André", 306, 481),
    ("telepherique", "Téléphérique de la Bastille", 102, 467),
    ("jardin-de-ville", "Jardin de Ville", 189, 363),
    ("notre-dame", "Cathédrale Notre-Dame", 577, 436),
    ("musee", "Musée de Grenoble", 594, 667),
    ("museum", "Muséum de Grenoble", 857, -70),
    ("hotel-de-ville", "Hôtel de Ville", 963, -243),
    ("tour-perret", "Tour Perret · parc Paul Mistral", 888, -425),
    ("la-bobine", "La Bobine", 949, -618),
    ("stade-des-alpes", "Stade des Alpes", 1248, -125),
    ("palais-des-sports", "Palais des Sports", 1315, -338),
    ("caserne-de-bonne", "Caserne de Bonne", -36, -553),
    ("palais-de-justice", "Palais de Justice · Europole", -1001, 212),
    ("minatec", "Minatec · Presqu'île", -1280, 699),
    ("belle-electrique", "La Belle Électrique", -1559, -239),
    ("chu", "CHU Grenoble Alpes", 1853, 982),
    ("campus", "Campus · Université Grenoble Alpes", 3360, 408),
    ("grand-place", "Centre commercial Grand'Place", 631, -3371),
    ("pathe-echirolles", "Cinéma Pathé Échirolles", 163, -2685),
]

# Livraisons de sucre et de tisane : commerces IMAGINAIRES poses dans de vraies rues (adresse sans numero). Leurs noms
# ont ete compares aux lieux d'Overture : aucun vrai commerce de Grenoble ne s'appelle ainsi.
# (id, nom, rue ou caler le lieu, adresse affichee, est, nord, ce qu'il commande : sugar, tea ou both)
DELIVERY = [
    ("confiserie-du-cours", "Confiserie du Cours", "Cours Jean Jaurès", "cours Jean-Jaurès, Grenoble", -444, -300, "sugar"),
    ("morceau-de-sucre", "Épicerie Le Morceau de Sucre", "Cours Berriat", "cours Berriat, Grenoble", -860, -97, "sugar"),
    ("meringue-pressee", "Pâtisserie La Meringue Pressée", "Boulevard Maréchal Foch", "boulevard Maréchal-Foch, Grenoble",
     -260, -925, "sugar"),
    ("trois-tilleuls", "Herboristerie Les Trois Tilleuls", "Avenue Maréchal Randon", "avenue Maréchal-Randon, Grenoble",
     900, 922, "tea"),
    ("tisanerie-du-quai", "La Tisanerie du Quai", "Quai Perrière", "quai Perrière, Grenoble", 200, 604, "tea"),
    ("la-verveine", "Salon de thé La Verveine", "Rue Lesdiguières", "rue Lesdiguières, Grenoble", 150, -251, "both"),
    ("theiere-championnet", "La Théière de Championnet", "Rue Nicolas Chorier", "rue Nicolas-Chorier, Grenoble",
     -700, -362, "tea"),
    ("moulin-a-sucre", "Le Moulin à Sucre", "Boulevard Gambetta", "boulevard Gambetta, Grenoble", 30, -280, "both"),
]
# Ou l'on charge la marchandise (imaginaires eux aussi).
SUPPLIERS = [
    ("entrepot-du-drac", "Entrepôt Sucre & Plantes du Drac", "Rue Pierre Semard", "rue Pierre-Semard, Grenoble",
     -1100, 302, "both"),
    ("comptoir-camomille", "Comptoir Sucre et Camomille", "Rue des Alliés", "rue des Alliés, Grenoble", 300, -2021, "both"),
]
# Le vrai hotel de police (Overture, confiance 0,99) : l'arrivee de l'Operation Donut.
POLICE = [
    ("hotel-de-police", "Hôtel de police", "Boulevard Maréchal Leclerc", "36 boulevard Maréchal Leclerc, Grenoble", 920, 508),
]

# Un lieu plus loin que ca de toute route n'est pas garde.
MAX_SNAP_M = 120.0
# Un lieu cale sur une rue nommee la cherche jusqu'a cette distance.
MAX_SNAP_STREET_M = 250.0
# Preference pour les vraies rues : metres ajoutes a la distance selon la classe.
CLASS_PENALTY = {"service": 8.0, "living_street": 4.0, "pedestrian": 25.0, "track": 30.0, "unknown": 10.0}
# Deux stands jamais plus proches que ca sur la chaussee (concessions voisines).
MIN_GAP_M = 20.0


def log(*a):
    print(*a, flush=True)


class Road:
    """Morceau de route roulable de la carte, hors pont et tunnel, avec la hauteur de sa chaussee et son nom."""
    def __init__(self, q, h, cls, width, name=""):
        self.q, self.h, self.cls, self.w, self.name = q, h, cls, width, name
        seg = np.linalg.norm(np.diff(q, axis=0), axis=1)
        self.d = np.concatenate([[0.0], np.cumsum(seg)])
        self.line = LineString(q)

    def at(self, s):
        s = float(np.clip(s, 0.0, self.d[-1]))
        x, y = np.interp(s, self.d, self.q[:, 0]), np.interp(s, self.d, self.q[:, 1])
        k = int(np.clip(np.searchsorted(self.d, s) - 1, 0, len(self.q) - 2))
        t = self.q[k + 1] - self.q[k]
        t = t / max(np.linalg.norm(t), 1e-9)
        return np.array([x, y]), t, float(np.interp(s, self.d, self.h))


def load_roads(cache, ter):
    table = pq.read_table(os.path.join(cache, "roads.parquet"))
    geoms = shapely.from_wkb(table.column("geometry").to_pylist())
    import build_grenoble_courses as bgc    # noms des rues (Overture), telecharges une fois dans le cache
    nt = pq.read_table(bgc.fetch_names(cache))
    names = dict(zip(nt.column("id").to_pylist(), nt.column("name").to_pylist()))
    roads = []
    for rid, g, st, cl, fl in zip(table.column("id").to_pylist(), geoms, table.column("subtype").to_pylist(),
                                  table.column("class").to_pylist(), table.column("road_flags").to_pylist()):
        if st != "road" or g is None or g.geom_type != "LineString":
            continue
        cl = cl or "unknown"
        if cl not in bg.ROAD_WIDTH:
            continue
        w, lift = bg.ROAD_WIDTH[cl], bg.ROAD_LIFT[cl]
        p = np.asarray(shapely.segmentize(bg.project_geom(g), 6.0).coords)[:, :2]
        if len(p) < 2:
            continue
        dist = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))])
        if dist[-1] < 1.0:
            continue
        frac = dist / dist[-1]
        bad = bg.range_mask(frac, fl, "is_tunnel") | bg.range_mask(frac, fl, "is_covered") | bg.range_mask(frac, fl, "is_bridge")
        keep = (np.abs(p[:, 0]) < bg.CITY_HALF) & (np.abs(p[:, 1]) < bg.CITY_HALF) & ~bad
        k = 0
        while k < len(p):
            if not keep[k]:
                k += 1
                continue
            e = k
            while e + 1 < len(p) and keep[e + 1]:
                e += 1
            if e > k:
                q = p[k:e + 1]
                t = np.gradient(q, axis=0)
                t /= np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-9)
                n = np.stack([-t[:, 1], t[:, 0]], -1)
                # Meme hauteur que la chaussee du maillage (build_roads, hors pont).
                h = np.maximum.reduce([ter.height(q[:, 0], q[:, 1]), ter.height(*(q + n * w / 2).T),
                                       ter.height(*(q - n * w / 2).T)]) + lift
                roads.append(Road(q, h, cl, w, names.get(rid) or ""))
            k = e + 1
    log("routes roulables (hors ponts et tunnels) :", len(roads))
    return roads


def load_footprints(cache):
    table = pq.read_table(os.path.join(cache, "buildings.parquet"))
    out = []
    for g, u in zip(shapely.from_wkb(table.column("geometry").to_pylist()), table.column("is_underground").to_pylist()):
        if u:
            continue
        for poly in bg.polygons_of(g):
            poly = bg.project_geom(poly)
            if abs(poly.centroid.x) > bg.CITY_HALF or abs(poly.centroid.y) > bg.CITY_HALF or poly.area < 8:
                continue
            poly = poly.simplify(0.25)
            if not poly.is_empty and poly.geom_type == "Polygon" and poly.is_valid:
                out.append(poly)
    log("batiments :", len(out))
    return out


def ue_yaw(direction):
    """Cap Unreal (X est, Y sud) d'une direction (est, nord)."""
    return math.degrees(math.atan2(-direction[1], direction[0]))


def place(kind, ident, name, e, n, roads, tree, buildings, btree, ter, z0, placed, extra=None, street=None):
    """Cale le lieu sur la route la plus proche ; avec street, sur cette rue (jusqu'a MAX_SNAP_STREET_M)."""
    poi = np.array([e, n], float)
    best = None
    limit = MAX_SNAP_STREET_M if street else MAX_SNAP_M
    for i in tree.query(Point(poi).buffer(limit)):
        r = roads[i]
        if street and r.name != street:
            continue
        s = r.line.project(Point(poi))
        p, _, _ = r.at(s)
        dist = float(np.linalg.norm(p - poi))
        if dist > limit:
            continue
        score = dist + CLASS_PENALTY.get(r.cls, 0.0)
        if best is None or score < best[0]:
            best = (score, dist, r, s)
    if best is None and street:
        raise RuntimeError(f"{name} : la rue {street!r} n'est pas a moins de {limit:.0f} m de ({e}, {n})")
    if best is None:
        log(f"  !! {name} : aucune route a moins de {MAX_SNAP_M:.0f} m, ignore")
        return None
    _, dist, r, s = best
    # Concessions voisines : chacune sa place le long du trottoir.
    for _ in range(4):
        p, t, _ = r.at(s)
        if all(np.linalg.norm(p - o) >= MIN_GAP_M for o in placed):
            break
        s = s + MIN_GAP_M + 2.0 if s + MIN_GAP_M + 2.0 <= r.d[-1] else s - MIN_GAP_M - 2.0
    p, t, h = r.at(s)
    # Sens de circulation : le lieu a droite. A droite de (dx, dy) : (dy, -dx).
    right = np.array([t[1], -t[0]])
    if np.dot(poi - p, right) < 0:
        t, right = -t, -right
    lane = p + right * (r.w / 4.0)
    # Le stand sur le trottoir, devant le lieu, sans entrer dans un batiment.
    stand = None
    for off in (r.w / 2 + 3.0, r.w / 2 + 1.6, r.w / 2 + 0.6):
        c = p + right * off
        disc = Point(c).buffer(1.4)
        if not any(buildings[j].intersects(disc) for j in btree.query(disc)):
            stand = c
            break
    if stand is None:
        stand = p + right * (r.w / 2 - 0.8)    # trottoir trop etroit : au bord de la chaussee
    sz = float(ter.height(np.array([stand[0]]), np.array([stand[1]]))[0])
    placed.append(p)
    item = {
        "kind": kind, "id": ident, "name": name,
        "road": [round(float(lane[0]), 2), round(float(lane[1]), 2), round(h - z0, 2)],
        "yaw": round(ue_yaw(t), 1),
        "stand": [round(float(stand[0]), 2), round(float(stand[1]), 2), round(max(sz, h - 0.25) - z0, 2)],
        "standYaw": round(ue_yaw(-right), 1),
        "roadWidth": r.w, "roadClass": r.cls, "snapM": round(dist, 1),
    }
    if extra:
        item.update(extra)
    log(f"  {kind:10s} {name:45s} route {r.cls:12s} a {dist:5.1f} m" + (f"  ({r.name})" if street else ""))
    return item


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", default="cache")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    dem = bg.fetch(a.cache)
    tw = pq.read_table(os.path.join(a.cache, "water.parquet"))
    water = []
    for g, st in zip(shapely.from_wkb(tw.column("geometry").to_pylist()), tw.column("subtype").to_pylist()):
        if st in ("river", "water", "reservoir", "canal", "lake", "pond"):
            for p in bg.polygons_of(g):
                p = bg.project_geom(p).buffer(0).intersection(box(-bg.CITY_HALF, -bg.CITY_HALF, bg.CITY_HALF, bg.CITY_HALF))
                for q in (bg.polygons_of(p) if p.geom_type != "GeometryCollection" else
                          [g for g in p.geoms if g.geom_type == "Polygon"]):
                    if q.area > 20:
                        water.append(q)
    ter = bg.Terrain(dem, water)       # meme relief (et meme origine) que la carte
    z0 = ter.z0
    roads = load_roads(a.cache, ter)
    tree = shapely.STRtree([r.line for r in roads])
    buildings = load_footprints(a.cache)
    btree = shapely.STRtree(buildings)

    items, placed = [], []
    log("concessions :")
    for ident, name, brand, address, e, n in DEALERS:
        it = place("dealer", ident, name, e, n, roads, tree, buildings, btree, ter, z0, placed,
                   {"brand": brand, "address": address})
        if it:
            items.append(it)
    log("boutiques :")
    for kind, ident, name, brand, address, e, n in SHOPS:
        it = place(kind, ident, name, e, n, roads, tree, buildings, btree, ter, z0, placed, {"address": address})
        if it:
            items.append(it)
    log("stations-service :")
    for ident, name, brand, address, e, n in STATIONS:
        it = place("station", ident, name, e, n, roads, tree, buildings, btree, ter, z0, [],
                   {"brand": brand, "address": address})
        if it:
            items.append(it)
    log("taxi :")
    for ident, name, e, n in TAXI:
        it = place("taxi", ident, name, e, n, roads, tree, buildings, btree, ter, z0, [])
        if it:
            items.append(it)
    log("livraisons (commerces imaginaires) :")
    for ident, name, street, address, e, n, goods in DELIVERY:
        items.append(place("delivery", ident, name, e, n, roads, tree, buildings, btree, ter, z0, [],
                           {"address": address, "goods": goods, "fictional": True}, street=street))
    log("fournisseurs (imaginaires) :")
    for ident, name, street, address, e, n, goods in SUPPLIERS:
        items.append(place("supplier", ident, name, e, n, roads, tree, buildings, btree, ter, z0, [],
                           {"address": address, "goods": goods, "fictional": True}, street=street))
    log("police :")
    for ident, name, street, address, e, n in POLICE:
        items.append(place("police", ident, name, e, n, roads, tree, buildings, btree, ter, z0, [],
                           {"address": address}, street=street))

    out = {
        "format": "NOSSEN Grenoble places 1",
        "note": "metres est / nord depuis la place Victor-Hugo, hauteur au-dessus de l'origine de la carte ; "
                "cap Unreal (X est, Y sud) en degres ; road = point sur la chaussee, stand = trottoir ; "
                "les lieux marques fictional (livraisons, fournisseurs) sont des commerces imaginaires",
        "sources": "Overture Maps Foundation (places, release 2026-12-16.0) ; routes et batiments (c) contributeurs "
                   "OpenStreetMap (ODbL) via Overture ; relief Copernicus DEM GLO-30",
        "places": items,
    }
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out + ".part", "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, indent=1)
    os.replace(a.out + ".part", a.out)
    counts = {}
    for it in items:
        counts[it["kind"]] = counts.get(it["kind"], 0) + 1
    log("ecrit", a.out, ":", ", ".join(f"{k} {v}" for k, v in counts.items()))


if __name__ == "__main__":
    main()
