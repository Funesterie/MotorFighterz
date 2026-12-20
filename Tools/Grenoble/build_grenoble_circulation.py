#!/usr/bin/env python3
"""Circulation de Grenoble pour NOSSEN : les voies des voitures et des deux-roues sur les vraies rues.

Ecrit Content/NossenData/Grenoble/grenoble_circulation.json, lu par le jeu (AMFGrenobleTraffic) a cote de
grenoble.mfgeo, grenoble_tram.json et grenoble_bus.json.

Les rues sont celles de la carte du jeu (memes morceaux et meme hauteur de chaussee que build_grenoble.py, comme les
courses et les bus). Chaque rue entre deux carrefours donne une voie par sens autorise, a droite de son axe (dans une
rue a sens unique : une voie, au milieu ou sur la droite). Les carrefours voisins (une avenue a deux chaussees qui en
croise une autre) sont regroupes. A chaque carrefour, les voies qui arrivent sont reparties en groupes qui peuvent
passer ensemble (les deux sens d'une meme rue) : le jeu fait passer les groupes chacun son tour, le plus long pour la
plus grande rue. On ne garde que les voies d'ou l'on peut toujours repartir (le plus grand morceau fortement connexe :
pas d'impasse a sens unique ou une voiture resterait coincee). Des places de stationnement le long des trottoirs
recoivent les motos et les trottinettes garees.

Sens uniques et limites de vitesse : Overture Maps Foundation (transportation, release 2026-12-16.0),
(c) contributeurs OpenStreetMap (ODbL). Grenoble est en "ville 30" : 30 km/h dans les rues, 50 sur les grands axes,
sauf limite connue. Relief : Copernicus DEM GLO-30.

Usage :
  python build_grenoble_circulation.py --cache cache --out ../../Content/NossenData/Grenoble/grenoble_circulation.json
                                       [--preview circulation.png]
"""
import argparse
import json
import math
import os
import sys

import numpy as np
import pyarrow.parquet as pq
import shapely
from shapely.geometry import box

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_grenoble as bg
import build_grenoble_courses as bc

# ---------------------------------------------------------------- reglages

CLASSES = ["motorway", "trunk", "primary", "secondary", "tertiary", "unclassified", "residential", "living_street"]
RANK = {c: len(CLASSES) - i for i, c in enumerate(CLASSES)}      # autoroute 8 ... zone de rencontre 1
SPEED = {"motorway": 90, "trunk": 70, "primary": 50, "secondary": 50, "tertiary": 30, "unclassified": 30,
         "residential": 30, "living_street": 20}                 # km/h : Grenoble "ville 30"
CAR_MODES = {"vehicle", "motor_vehicle", "car", "motorcycle"}
CLUSTER_LINK = 25.0     # deux carrefours relies par une rue plus courte que ca n'en font qu'un...
CLUSTER_SPAN = 55.0     # ... tant que le groupe tient dans ce diametre
AXIS_COS = math.cos(math.radians(35.0))   # deux arrivees de meme direction (ou opposees) passent ensemble
HEADING_BACK = 8.0      # direction d'arrivee : les 8 derniers metres de la voie
STOP_MIN, STOP_MAX = 3.0, 10.0
PARK_CLASSES = ("residential", "unclassified", "tertiary")
PARK_MIN_WIDTH = 8.0    # pas de deux-roues gares dans les rues plus etroites (la voiture ne passerait plus)
PARK_GAP = 220.0         # un groupe de deux-roues gares tous les 220 m environ...
PARK_CLEAR = 22.0       # ... a plus de 22 m d'un carrefour
PARK_SEED = 1956


def log(*a):
    print(*a, flush=True)


# ---------------------------------------------------------------- donnees

def fetch_rules(cache):
    """Sens interdits, limites de vitesse et sous-classe de chaque troncon (Overture), telecharges une fois."""
    path = os.path.join(cache, "road_rules.parquet")
    if os.path.exists(path):
        return path
    import pyarrow.dataset as ds, pyarrow.fs as pafs
    proxy = os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy")
    fs = pafs.S3FileSystem(anonymous=True, region="us-west-2", proxy_options=proxy) if proxy else \
        pafs.S3FileSystem(anonymous=True, region="us-west-2")
    W, S, E, N = bg.lonlat_bounds(bg.CITY_HALF + 200.0)
    b = lambda k: ds.field(("bbox", k))
    log("telechargement des sens et vitesses Overture")
    d = ds.dataset(f"overturemaps-us-west-2/{bg.OVERTURE_RELEASE}/theme=transportation/type=segment/",
                   filesystem=fs, format="parquet")
    t = d.to_table(columns=["id", "subclass", "access_restrictions", "speed_limits"],
                   filter=(b("xmin") < E) & (b("xmax") > W) & (b("ymin") < N) & (b("ymax") > S))
    pq.write_table(t, path + ".part")
    os.replace(path + ".part", path)
    return path


def plain(when):
    """Une regle qui vaut tout le temps, pour tout le monde (pas d'horaire, de vehicule ni d'usage particulier)."""
    if not when:
        return True
    return not (when.get("during") or when.get("using") or when.get("recognized") or when.get("vehicle"))


def car_rules(access, limits):
    """(avant permis, arriere permis, vitesse en km/h ou None) pour une voiture sur tout le troncon."""
    fwd = bwd = True
    for r in access or []:
        when = r.get("when") or {}
        if r.get("between") or r.get("access_type") != "denied" or not plain(when):
            continue
        modes = when.get("mode")
        if modes and not (set(modes) & CAR_MODES):
            continue
        heading = when.get("heading")
        if heading == "forward":
            fwd = False
        elif heading == "backward":
            bwd = False
        else:
            fwd = bwd = False
    speed = None
    for s in limits or []:
        when = s.get("when") or {}
        mx = s.get("max_speed")
        if s.get("between") or not mx or not plain(when) or when.get("heading") or when.get("mode"):
            continue
        v = float(mx["value"]) * (1.609 if mx.get("unit") == "mph" else 1.0)
        speed = v if speed is None else min(speed, v)
    return fwd, bwd, speed


def load_terrain(cache):
    """Meme relief (et meme origine) que la carte, comme build_grenoble_bus."""
    dem = bg.fetch(cache)
    tw = pq.read_table(os.path.join(cache, "water.parquet"))
    water = []
    for g, st in zip(shapely.from_wkb(tw.column("geometry").to_pylist()), tw.column("subtype").to_pylist()):
        if st in ("river", "water", "reservoir", "canal", "lake", "pond"):
            for p in bg.polygons_of(g):
                p = bg.project_geom(p).buffer(0).intersection(box(-bg.CITY_HALF, -bg.CITY_HALF, bg.CITY_HALF,
                                                                  bg.CITY_HALF))
                for q in (bg.polygons_of(p) if p.geom_type != "GeometryCollection" else
                          [g for g in p.geoms if g.geom_type == "Polygon"]):
                    if q.area > 20:
                        water.append(q)
    return bg.Terrain(dem, water)


# ---------------------------------------------------------------- graphe des rues

class Piece:
    """Morceau de rue entre deux sommets partages : points (est, nord), hauteur, largeur, classe et regles."""
    __slots__ = ("a", "b", "q", "h", "w", "cls", "fwd", "bwd", "speed", "length")

    def __init__(self, a, b, q, h, w, cls, fwd, bwd, speed):
        self.a, self.b, self.q, self.h, self.w = a, b, q, h, w
        self.cls, self.fwd, self.bwd, self.speed = cls, fwd, bwd, speed
        self.length = float(np.sum(np.linalg.norm(np.diff(q, axis=0), axis=1)))


class Way:
    """Rue d'un carrefour au suivant (morceaux de memes regles mis bout a bout)."""
    __slots__ = ("a", "b", "q", "h", "w", "cls", "fwd", "bwd", "speed", "length")


def build_graph(cache, ter):
    table = pq.read_table(os.path.join(cache, "roads.parquet"))
    rt = pq.read_table(fetch_rules(cache))
    rules = {}
    for rid, sub, acc, lim in zip(rt.column("id").to_pylist(), rt.column("subclass").to_pylist(),
                                  rt.column("access_restrictions").to_pylist(), rt.column("speed_limits").to_pylist()):
        rules[rid] = (sub, car_rules(acc, lim))
    runs, dropped = [], {}
    for rid, g, st, cl, fl in zip(table.column("id").to_pylist(), shapely.from_wkb(table.column("geometry").to_pylist()),
                                  table.column("subtype").to_pylist(), table.column("class").to_pylist(),
                                  table.column("road_flags").to_pylist()):
        if st != "road" or g is None or g.geom_type != "LineString":
            continue
        cl = cl or "unknown"
        if cl not in bg.ROAD_WIDTH:
            continue
        sub, (fwd, bwd, speed) = rules.get(rid, (None, (True, True, None)))
        car = cl in RANK and (fwd or bwd) and sub not in ("driveway", "parking_aisle", "alley")
        for q, h, w in bc.Network.road_runs(g, cl, fl, ter):
            if car:
                runs.append((q, h, w, cl, fwd, bwd, speed))
            else:
                dropped[cl] = dropped.get(cl, 0) + 1
    log(f"{len(runs)} bouts de rue pour les voitures ; laisses de cote : "
        + ", ".join(f"{k} {v}" for k, v in sorted(dropped.items(), key=lambda kv: -kv[1])))
    # Carrefours : un sommet partage par deux bouts (ou une extremite), comme build_grenoble_courses.
    count, keys = {}, []
    for q, *_ in runs:
        k = [(int(round(x * 100.0)), int(round(y * 100.0))) for x, y in q]
        keys.append(k)
        for i, kk in enumerate(k):
            count[kk] = count.get(kk, 0) + (2 if i in (0, len(k) - 1) else 1)
    node_of, xy, pieces = {}, [], []

    def node(kk):
        n = node_of.get(kk)
        if n is None:
            n = node_of[kk] = len(xy)
            xy.append((kk[0] / 100.0, kk[1] / 100.0))
        return n

    for (q, h, w, cl, fwd, bwd, speed), k in zip(runs, keys):
        start = 0
        for i in range(1, len(k)):
            if count[k[i]] < 2:
                continue
            p = Piece(node(k[start]), node(k[i]), q[start:i + 1], h[start:i + 1], np.full(i + 1 - start, w), cl,
                      fwd, bwd, speed)
            if p.length > 0.05 and p.a != p.b:
                pieces.append(p)
            start = i
    return np.array(xy), pieces


def merge_ways(n_nodes, pieces):
    """Met bout a bout les morceaux qui se suivent sans carrefour (sommet a deux morceaux de memes regles)."""
    inc = [[] for _ in range(n_nodes)]
    for i, p in enumerate(pieces):
        inc[p.a].append(i)
        inc[p.b].append(i)

    def along(p, d):          # regles dans le sens de parcours d (+1 de a vers b)
        return (p.fwd, p.bwd) if d > 0 else (p.bwd, p.fwd)

    def through(n):
        if len(inc[n]) != 2 or inc[n][0] == inc[n][1]:
            return False
        p, r = pieces[inc[n][0]], pieces[inc[n][1]]
        dp = 1 if p.b == n else -1          # p arrive au sommet n
        dr = 1 if r.a == n else -1          # r en repart
        return p.cls == r.cls and p.speed == r.speed and along(p, dp) == along(r, dr)

    passing = np.array([through(n) for n in range(n_nodes)])
    seen = np.zeros(len(pieces), bool)
    ways = []

    def walk(n0, i0):
        chain, n, i = [], n0, i0
        while True:
            p = pieces[i]
            d = 1 if p.a == n else -1
            chain.append((i, d))
            seen[i] = True
            n = p.b if d > 0 else p.a
            if not passing[n] or n == n0:
                return chain
            i = inc[n][0] if inc[n][1] == i else inc[n][1]
            if seen[i]:
                return chain

    starts = [(n, i) for n in range(n_nodes) if not passing[n] for i in inc[n]]
    for n, i in starts + [(pieces[i].a, i) for i in range(len(pieces))]:
        if not seen[i]:
            ways.append(walk(n, i))
    out = []
    for chain in ways:
        qs, hs, ws = [], [], []
        for k, (i, d) in enumerate(chain):
            p = pieces[i]
            q, h, w = (p.q, p.h, p.w) if d > 0 else (p.q[::-1], p.h[::-1], p.w[::-1])
            s = 0 if k == 0 else 1
            qs.append(q[s:]), hs.append(h[s:]), ws.append(w[s:])
        first, last = pieces[chain[0][0]], pieces[chain[-1][0]]
        way = Way()
        way.a = first.a if chain[0][1] > 0 else first.b
        way.b = last.b if chain[-1][1] > 0 else last.a
        way.q, way.h, way.w = np.concatenate(qs), np.concatenate(hs), np.concatenate(ws)
        way.cls, way.speed = first.cls, first.speed
        way.fwd, way.bwd = (first.fwd, first.bwd) if chain[0][1] > 0 else (first.bwd, first.fwd)
        way.length = float(np.sum(np.linalg.norm(np.diff(way.q, axis=0), axis=1)))
        if way.length > 0.5:
            out.append(way)
    return out


def tangents(q):
    t = np.gradient(q, axis=0)
    return t / np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-9)


def lane_offset(w, oneway):
    """Ecart a droite de l'axe : a cote du bus dans les rues a double sens, au milieu ou a droite a sens unique."""
    return np.maximum(0.0, w / 2.0 - 2.8) if oneway else np.clip(w * 0.22, 1.5, 3.5)


# ---------------------------------------------------------------- voies et carrefours

def find(parent, i):
    while parent[i] != i:
        parent[i] = parent[parent[i]]
        i = parent[i]
    return i


def build(cache, ter):
    xy, pieces = build_graph(cache, ter)
    ways = merge_ways(len(xy), pieces)
    deg = np.zeros(len(xy), int)
    for w in ways:
        deg[w.a] += 1
        deg[w.b] += 1
    log(f"{len(ways)} rues entre carrefours, {int((deg >= 3).sum())} carrefours, {int((deg == 1).sum())} impasses")

    # Carrefours voisins regroupes (les plus courtes liaisons d'abord, dans un diametre limite).
    parent = list(range(len(xy)))
    lo, hi = xy.copy(), xy.copy()
    for w in sorted(ways, key=lambda w: w.length):
        if w.length >= CLUSTER_LINK:
            break
        if deg[w.a] < 3 or deg[w.b] < 3:
            continue
        ra, rb = find(parent, w.a), find(parent, w.b)
        if ra == rb:
            continue
        nlo, nhi = np.minimum(lo[ra], lo[rb]), np.maximum(hi[ra], hi[rb])
        if np.linalg.norm(nhi - nlo) > CLUSTER_SPAN:
            continue
        parent[rb] = ra
        lo[ra], hi[ra] = nlo, nhi
    cluster_of = np.full(len(xy), -1)
    members = {}
    for n in np.nonzero(deg >= 3)[0]:
        r = find(parent, n)
        members.setdefault(r, []).append(n)
    for cid, (r, ns) in enumerate(sorted(members.items())):
        cluster_of[ns] = cid
    clusters = [ns for _, ns in sorted(members.items())]

    # Voies : une par sens autorise.
    lanes = []
    for wi, w in enumerate(ways):
        oneway = not (w.fwd and w.bwd)
        t = tangents(w.q)
        right = np.c_[t[:, 1], -t[:, 0]]
        off = lane_offset(w.w, oneway)
        for d, ok in ((1, w.fwd), (-1, w.bwd)):
            if not ok:
                continue
            q = w.q + right * off[:, None] if d > 0 else (w.q - right * off[:, None])[::-1]
            h = w.h if d > 0 else w.h[::-1]
            lanes.append({"way": wi, "dir": d, "s": w.a if d > 0 else w.b, "e": w.b if d > 0 else w.a,
                          "q": q, "h": h, "w": float(np.median(w.w)), "cls": w.cls, "oneway": oneway,
                          "speed": int(round(w.speed)) if w.speed else SPEED[w.cls], "length": w.length})
    starts = {}
    for li, l in enumerate(lanes):
        starts.setdefault(l["s"], []).append(li)
    for li, l in enumerate(lanes):
        nxt = [k for k in starts.get(l["e"], []) if lanes[k]["way"] != l["way"]]
        if not nxt:          # impasse : demi-tour
            nxt = [k for k in starts.get(l["e"], [])]
        l["next"] = nxt

    # Seulement le plus grand morceau fortement connexe.
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    src = [li for li, l in enumerate(lanes) for _ in l["next"]]
    dst = [k for l in lanes for k in l["next"]]
    g = coo_matrix((np.ones(len(src)), (src, dst)), shape=(len(lanes), len(lanes)))
    _, comp = connected_components(g, directed=True, connection="strong")
    big = np.argmax(np.bincount(comp))
    keep = np.nonzero(comp == big)[0]
    new = np.full(len(lanes), -1)
    new[keep] = np.arange(len(keep))
    total = sum(l["length"] for l in lanes)
    lanes = [lanes[i] for i in keep]
    for l in lanes:
        l["next"] = [int(new[k]) for k in l["next"] if new[k] >= 0]
    log(f"{len(lanes)} voies gardees ({sum(l['length'] for l in lanes) / 1000:.0f} km sur {total / 1000:.0f} km), "
        f"{sum(1 for l in lanes if l['oneway'])} a sens unique")

    # Carrefours : voies qui arrivent du dehors, groupes qui passent ensemble, ligne d'arret.
    width_at = {}
    for w in ways:
        for n in (w.a, w.b):
            width_at.setdefault(n, []).append(float(np.median(w.w)))
    approaches = {}
    for li, l in enumerate(lanes):
        cid = cluster_of[l["e"]]
        l["junction"], l["stop"] = -1, 0.0
        if cid < 0 or cluster_of[l["s"]] == cid:
            continue
        others = sorted(width_at.get(l["e"], [l["w"]]), reverse=True)
        cross = others[1] if len(others) > 1 and others[0] == l["w"] else others[0]
        l["junction"] = int(cid)
        l["stop"] = float(min(np.clip(cross / 2.0 + 1.0, STOP_MIN, STOP_MAX), 0.45 * l["length"]))
        approaches.setdefault(int(cid), []).append(li)
    junctions = []
    jmap = {}
    for cid, lis in sorted(approaches.items()):
        groups = []
        for li in sorted(lis, key=lambda k: -RANK[lanes[k]["cls"]]):
            q = lanes[li]["q"]
            cum = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))])
            k = int(np.searchsorted(cum, cum[-1] - HEADING_BACK))
            k = min(max(k, 0), len(q) - 2)
            hd = q[-1] - q[k]
            hd = hd / max(np.linalg.norm(hd), 1e-9)
            for gr in groups:
                if abs(float(hd @ gr["dir"])) > AXIS_COS:
                    gr["lanes"].append(li)
                    break
            else:
                groups.append({"dir": hd, "lanes": [li]})
        if len(groups) < 2:          # une seule direction : rien a regler, la file d'attente suffit
            for li in lis:
                lanes[li]["junction"] = -1
            continue
        ns = clusters[cid]
        centre = xy[ns].mean(0)
        radius = max(float(np.max(np.linalg.norm(xy[ns] - centre, axis=1))), 0.0) + 8.0
        jmap[cid] = len(junctions)
        junctions.append({"c": centre, "r": radius, "groups": [g["lanes"] for g in groups]})
    for l in lanes:
        if l["junction"] >= 0:
            l["junction"] = jmap[l["junction"]]
    log(f"{len(junctions)} carrefours reglES ({sum(len(j['groups']) for j in junctions)} groupes), "
        f"{sum(1 for l in lanes if l['junction'] >= 0)} voies qui y arrivent")
    return lanes, junctions, ways, deg


def parking(ways, cache, ter):
    """Petits groupes entre chaussee et facade, jamais sur une autre chaussee."""
    def projected(name):
        table = pq.read_table(os.path.join(cache, name + ".parquet"))
        return table, bg.project_geom(shapely.from_wkb(table.column("geometry").to_pylist()))

    roads, lines = projected("roads")
    widths = np.array([bg.ROAD_WIDTH.get(c or "unknown", 0.) if st == "road" else 0.
                       for c, st in zip(roads["class"].to_pylist(), roads["subtype"].to_pylist())])
    streets = shapely.STRtree(shapely.buffer(lines[widths > 0], widths[widths > 0] / 2., quad_segs=12))
    walls = shapely.STRtree(projected("buildings")[1])
    water = shapely.STRtree(projected("water")[1])
    rails = shapely.STRtree(projected("rails")[1]) if os.path.exists(os.path.join(cache, "rails.parquet")) else None
    rng = np.random.default_rng(PARK_SEED)
    spots = []
    occupied = set()
    for w in ways:
        if w.cls not in PARK_CLASSES or np.median(w.w) < PARK_MIN_WIDTH or w.length < 2 * PARK_CLEAR + 10:
            continue
        cum = np.r_[0., np.cumsum(np.linalg.norm(np.diff(w.q, axis=0), axis=1))]
        for s in np.arange(PARK_CLEAR + rng.uniform(0, PARK_GAP), w.length - PARK_CLEAR - 4, PARK_GAP):
            i = np.searchsorted(cum, s)
            t = w.q[i] - w.q[i-1]
            t /= np.linalg.norm(t)
            width = float(np.interp(s, cum, w.w))
            axis = w.q[i-1] + t * (s - cum[i-1])
            kind = int(rng.random() > 0.4)
            gap = 2.65 if kind == 0 else 1.65
            for side in rng.permutation([-1, 1]):
                right = np.array([t[1], -t[0]]) * side
                xy = np.round(axis + right * (width / 2 + 1.55) + np.array([[0.], [gap]]) * t, 1)
                # Clearance around the entire pair, including rounding to decimetres.
                row = shapely.LineString(xy)
                if (streets.query(row, "dwithin", distance=1.3).size or
                        water.query(row, "dwithin", distance=2.).size or
                        (rails and rails.query(row, "dwithin", distance=4.).size) or
                        walls.query(row, "dwithin", distance=1.4).size or
                        not walls.query(row, "dwithin", distance=6.).size):
                    continue
                cell = tuple(np.floor(xy[0] / 20.).astype(int))
                if any((cell[0]+x, cell[1]+y) in occupied for x in (-1, 0, 1) for y in (-1, 0, 1)):
                    continue
                z = ter.height(xy[:, 0], xy[:, 1])
                if abs(z[0]-z[1]) > 0.10 or abs(z[0]-np.interp(s, cum, w.h)) > 0.6:
                    continue
                yaw = math.degrees(math.atan2(t[1]*side, t[0]*side))
                occupied.add(cell)
                spots.extend((x, y, h, yaw, kind) for (x, y), h in zip(xy, z))
                break
    return spots


# ---------------------------------------------------------------- sortie

def dm(v):
    return int(round(float(v) * 10.0))


def preview(path, lanes, junctions, spots, size=2000):
    img = np.full((size, size, 3), 18, np.uint8)
    half = bg.CITY_HALF
    colors = {8: (255, 120, 60), 7: (255, 170, 60), 6: (250, 220, 90), 5: (230, 230, 150), 4: (180, 180, 180),
              3: (130, 130, 130), 2: (110, 110, 110), 1: (90, 90, 140)}

    def px(p):
        return (np.clip((p[:, 0] + half) / (2 * half) * (size - 1), 0, size - 1).astype(int),
                np.clip((half - p[:, 1]) / (2 * half) * (size - 1), 0, size - 1).astype(int))

    for l in sorted(lanes, key=lambda l: RANK[l["cls"]]):
        q = l["q"]
        seg = np.linalg.norm(np.diff(q, axis=0), axis=1)
        pts = [q[0]]
        for a, b, d in zip(q[:-1], q[1:], seg):
            n = max(int(d / 1.5), 1)
            pts.extend(a + (b - a) * (np.arange(1, n + 1)[:, None] / n))
        x, y = px(np.array(pts))
        img[y, x] = colors[RANK[l["cls"]]]
    for j in junctions:
        x, y = px(j["c"][None, :])
        c = (255, 60, 60) if len(j["groups"]) >= 3 else (255, 120, 200)
        img[max(y[0] - 2, 0):y[0] + 3, max(x[0] - 2, 0):x[0] + 3] = c
    if spots:
        x, y = px(np.array([[s[0], s[1]] for s in spots]))
        img[y, x] = (80, 230, 120)
    bc.write_png(path, img)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", default="cache")
    ap.add_argument("--out", required=True)
    ap.add_argument("--preview")
    a = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")
    ter = load_terrain(a.cache)
    lanes, junctions, ways, deg = build(a.cache, ter)
    spots = parking(ways, a.cache, ter)
    z0 = ter.z0
    log(f"{len(spots)} deux-roues gares ({sum(1 for s in spots if s[4] == 0)} motos, "
        f"{sum(1 for s in spots if s[4] == 1)} trottinettes)")
    out = {
        "format": "NOSSEN Grenoble circulation 1",
        "note": "decimetres est / nord depuis la place Victor-Hugo, hauteur au-dessus de l'origine de la carte ; "
                "lanes[] = [vitesse km/h, rang de la rue (8 autoroute ... 1 zone de rencontre), carrefour regle ou -1, "
                "recul de la ligne d'arret (dm), largeur de la rue (dm), sens unique (0/1), points x,y,z...] : une voie "
                "a droite de l'axe, dans le sens de roulage ; next[i] = voies ou l'on peut continuer au bout de la "
                "voie i ; junctions[] = [x, y, rayon, groupes de voies qui passent ensemble (le premier : la grande "
                "rue)] ; parking[] = [x, y, z, cap (degres x 10), 0 moto / 1 trottinette]",
        "sources": "rues, sens uniques et limites : (c) contributeurs OpenStreetMap (ODbL) via Overture Maps "
                   f"Foundation ({bg.OVERTURE_RELEASE}) ; relief Copernicus DEM GLO-30 ; Grenoble ville 30",
        "lanes": [[l["speed"], RANK[l["cls"]], l["junction"], dm(l["stop"]), dm(l["w"]), int(l["oneway"]),
                   [v for p, hh in zip(l["q"], l["h"]) for v in (dm(p[0]), dm(p[1]), dm(hh - z0))]] for l in lanes],
        "next": [l["next"] for l in lanes],
        "junctions": [[dm(j["c"][0]), dm(j["c"][1]), dm(j["r"]), j["groups"]] for j in junctions],
        "off_road_parking": True,
        "parking": [[dm(x), dm(y), dm(z - z0), int(round(yaw * 10.0)) % 3600, k] for x, y, z, yaw, k in spots],
    }
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out + ".part", "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, separators=(",", ":"))
    os.replace(a.out + ".part", a.out)
    log(f"ecrit {a.out} ({os.path.getsize(a.out) // 1024} Ko)")
    if a.preview:
        preview(a.preview, lanes, junctions, spots)
        log("apercu", a.preview)


if __name__ == "__main__":
    main()
