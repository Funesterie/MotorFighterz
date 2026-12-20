#!/usr/bin/env python3
"""Courses de rue et boucles des pilotes de Grenoble pour NOSSEN.

Ecrit Content/NossenData/Grenoble/grenoble_courses.json, lu par le jeu (AMFRaceDirector pour les courses,
AMFStreetRacers pour les pilotes qui roulent en ville) a cote de grenoble.mfgeo et grenoble_lieux.json.

Chaque parcours suit les vraies rues de la carte du jeu (memes routes, meme relief et meme hauteur de chaussee
que build_grenoble.py) : un plus court chemin entre des points de passage, qui prefere les grands axes et les
rues nommees de la course, sans demi-tour aux points de passage. Un point tous les 6 m au plus.

Noms des rues : Overture Maps Foundation (transportation, release 2026-12-16.0), (c) contributeurs
OpenStreetMap (ODbL). Relief : Copernicus DEM GLO-30.

Usage :
  python build_grenoble_courses.py --cache cache --out ../../Content/NossenData/Grenoble/grenoble_courses.json
"""
import argparse, heapq, json, math, os, sys

import numpy as np
import pyarrow.parquet as pq
import shapely
from shapely.geometry import box, LineString, Point

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_grenoble as bg

# ---------------------------------------------------------------- reglages

# Cout d'un metre selon la classe de la route : les courses restent sur les grands axes quand c'est possible.
COST = {"primary": 1.0, "secondary": 1.0, "tertiary": 1.15, "trunk": 1.4, "motorway": 3.0,
        "residential": 1.6, "unclassified": 1.7, "living_street": 3.0, "service": 5.0,
        "pedestrian": 6.0, "track": 10.0, "unknown": 4.0}
PREFERRED = 0.45        # facteur sur les rues nommees de la course
UTURN_PENALTY = 400.0   # metres ajoutes pour repartir dans l'autre sens a un point de passage
SNAP_RADIUS = 90.0
CHECKPOINT_SPACING = 260.0
DRAG_LENGTH = 402.0     # un quart de mile, comme la piste de drag

# Points de passage : (est, nord[, rue]) en metres depuis la place Victor-Hugo. Avec une rue, le point est cale sur
# cette rue ; sans, sur une rue de la liste "streets" de la course a moins de SNAP_RADIUS, sinon sur la plus proche.
JJ = "Cours Jean Jaurès"
LIB = "Cours de la Libération et du Général de Gaulle"
FOCH, JOFFRE, VALLIER, PAIN = ("Boulevard Maréchal Foch", "Boulevard Maréchal Joffre", "Boulevard Joseph Vallier",
                               "Boulevard Jean Pain")
RANDON, JONGKIND, LAVALETTE = "Avenue Maréchal Randon", "Quai Jongkind", "Place de Lavalette"
# Tour de l'Ile Verte : l'avenue Randon (la corde) vers le nord-est, puis tout l'arc du quai Jongkind le long de
# l'Isere, puis la place de Lavalette. Les points sur l'arc l'empechent de couper par la rue Bizanet.
ILE_VERTE = [(690, 658, RANDON), (995, 1020, RANDON), (1186, 1338, JONGKIND), (1093, 1416, JONGKIND),
             (923, 1437, JONGKIND), (786, 1306, JONGKIND), (735, 1040, JONGKIND), (605, 793, JONGKIND),
             (536, 621, LAVALETTE)]
COURSES = [
    dict(id="drag-rhin-et-danube", name="Le quart de mile Rhin-et-Danube", kind="drag",
         streets=["Avenue Rhin et Danube"],
         via=[(-1452, -1160, "Avenue Rhin et Danube"), (-1452, -1600, "Avenue Rhin et Danube")],
         reward=400, finish=100, pace=1.0, difficulty="DRAG"),
    dict(id="sprint-grands-cours", name="Les grands cours", kind="sprint",
         streets=[JJ, LIB], via=[(-335, 255, JJ), (-480, -500, JJ), (-975, -2900)],
         reward=700, finish=175, pace=0.95, difficulty="SPORT"),
    dict(id="sprint-grands-boulevards", name="Les Grands Boulevards", kind="sprint",
         streets=[VALLIER, FOCH, JOFFRE, PAIN],
         via=[(-1640, -1045, VALLIER), (-1000, -1000, VALLIER), (-150, -870, FOCH), (500, -620, JOFFRE),
              (950, -240, PAIN), (1370, 95, PAIN)],
         reward=800, finish=200, pace=0.96, difficulty="STREET"),
    dict(id="sprint-quais", name="Les quais de l'Isère", kind="sprint",
         streets=["Quai Claude Bernard", "Quai Créqui", "Quai Stéphane Jay", "Quai Claude Brosse", JONGKIND],
         via=[(-740, 600, "Quai Claude Bernard"), (-450, 380, "Quai Claude Bernard"), (-140, 390, "Quai Créqui"),
              (200, 500, "Quai Stéphane Jay"), (450, 640, "Quai Claude Brosse"), (605, 793, JONGKIND),
              (735, 1040, JONGKIND), (786, 1306, JONGKIND), (1000, 1450, JONGKIND)],
         reward=650, finish=160, pace=0.95, difficulty="STREET"),
    # Le triangle du centre : boulevard Gambetta, boulevard Foch, cours Jean-Jaurès, epingle place Dubedout.
    dict(id="circuit-centre", name="Le triangle du centre", kind="circuit", laps=2,
         streets=["Boulevard Gambetta", FOCH, JJ],
         via=[(-90, -60, "Boulevard Gambetta"), (150, -520, "Boulevard Gambetta"), (-100, -857, FOCH),
              (-480, -500, JJ), (-350, 150, JJ)],
         reward=900, finish=225, pace=0.95, difficulty="STREET"),
    dict(id="circuit-ile-verte", name="La boucle de l'Île Verte", kind="circuit", laps=2,
         streets=[RANDON, JONGKIND, LAVALETTE], via=ILE_VERTE,
         reward=850, finish=210, pace=0.96, difficulty="SPORT"),
    dict(id="sprint-bastille", name="La montée de la Bastille", kind="sprint",
         streets=["Chemin de la Bastille"],
         via=[(850, 1710, "Chemin de la Bastille"), (-40, 1110, "Chemin de la Bastille")],
         reward=750, finish=190, pace=0.92, difficulty="ÉLITE"),
]

# Boucles des pilotes qui roulent en ville : toujours sur les grands axes, autour du centre.
LOOPS = [
    dict(id="boulevards", name="Grands Boulevards et quais",
         streets=[JJ, "Quai Créqui", "Quai Stéphane Jay", "Quai Claude Brosse", "Boulevard Maréchal Leclerc",
                  PAIN, JOFFRE, FOCH],
         via=[(-480, -500, JJ), (-350, 150, JJ), (-140, 390, "Quai Créqui"), (200, 500, "Quai Stéphane Jay"),
              (450, 640, "Quai Claude Brosse"), (900, 500, "Boulevard Maréchal Leclerc"), (950, -240, PAIN),
              (500, -620, JOFFRE), (-150, -870, FOCH)]),
    dict(id="berriat", name="Berriat et Vallier",
         streets=["Cours Berriat", "Rue Ampère", VALLIER, JJ],
         via=[(-480, -100, "Cours Berriat"), (-1000, -95, "Cours Berriat"), (-1450, -500, "Rue Ampère"),
              (-1000, -1000, VALLIER), (-480, -500, JJ)]),
    dict(id="ile-verte", name="Île Verte", streets=[RANDON, JONGKIND, LAVALETTE], via=ILE_VERTE),
    # Stalingrad vers le sud depuis le boulevard (carrefour vers (228, -802)), les Allies vers l'est, Berthelot vers le
    # nord, puis le boulevard vers l'ouest jusqu'a Stalingrad : aucun point sur Foch a l'ouest du carrefour.
    dict(id="sud", name="Stalingrad et Berthelot",
         streets=["Rue de Stalingrad", "Rue des Alliés", "Avenue Marcelin Berthelot", JOFFRE, FOCH],
         via=[(224, -900, "Rue de Stalingrad"), (168, -1700, "Rue de Stalingrad"), (400, -2068, "Rue des Alliés"),
              (651, -1671, "Avenue Marcelin Berthelot"), (626, -1161, "Avenue Marcelin Berthelot"),
              (500, -620, JOFFRE)]),
    # Quais vers le nord-ouest, Esclangon vers le sud, Pierre-Semard en diagonale jusqu'au cours Berriat, Berriat vers
    # l'est, puis le cours Jean-Jaures vers le nord jusqu'au quai.
    dict(id="europole", name="Europole et Presqu'île",
         streets=["Quai Claude Bernard", "Quai de la Graille", "Rue Félix Esclangon", "Rue Pierre Semard",
                  "Cours Berriat", JJ],
         via=[(-546, 420, "Quai Claude Bernard"), (-811, 870, "Quai de la Graille"), (-1086, 697, "Rue Félix Esclangon"),
              (-1100, 300, "Rue Pierre Semard"), (-600, -104, "Cours Berriat"), (-366, 100, JJ)]),
]


def log(*a):
    print(*a, flush=True)


# ---------------------------------------------------------------- donnees

def fetch_names(cache):
    """Nom principal de chaque troncon de route (Overture), telecharge une fois dans le cache."""
    path = os.path.join(cache, "road_names.parquet")
    if os.path.exists(path):
        return path
    import pyarrow.dataset as ds, pyarrow.fs as pafs
    proxy = os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy")
    fs = pafs.S3FileSystem(anonymous=True, region="us-west-2", proxy_options=proxy) if proxy else \
        pafs.S3FileSystem(anonymous=True, region="us-west-2")
    W, S, E, N = bg.lonlat_bounds(bg.CITY_HALF + 200.0)
    b = lambda k: ds.field(("bbox", k))
    log("telechargement des noms de rues Overture")
    d = ds.dataset(f"overturemaps-us-west-2/{bg.OVERTURE_RELEASE}/theme=transportation/type=segment/",
                   filesystem=fs, format="parquet")
    t = d.to_table(columns={"id": ds.field("id"), "name": ds.field(("names", "primary"))},
                   filter=(b("xmin") < E) & (b("xmax") > W) & (b("ymin") < N) & (b("ymax") > S))
    pq.write_table(t, path + ".part")
    os.replace(path + ".part", path)
    return path


class Link:
    """Morceau de rue entre deux carrefours : polyligne (est, nord), hauteur de chaussee, classe, nom."""
    __slots__ = ("a", "b", "q", "h", "cls", "name", "w", "cum", "length", "line")

    def __init__(self, a, b, q, h, cls, name, w):
        self.a, self.b, self.q, self.h, self.cls, self.name, self.w = a, b, q, h, cls, name, w
        self.cum = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))])
        self.length = float(self.cum[-1])
        self.line = LineString(q)

    def piece(self, s0, s1):
        """Points de s0 a s1 (s1 < s0 : a l'envers), extremites interpolees."""
        lo, hi = (s0, s1) if s0 <= s1 else (s1, s0)
        lo, hi = float(np.clip(lo, 0.0, self.length)), float(np.clip(hi, 0.0, self.length))
        inner = np.nonzero((self.cum > lo + 1e-6) & (self.cum < hi - 1e-6))[0]
        ss = np.concatenate([[lo], self.cum[inner], [hi]])
        pts = np.c_[np.interp(ss, self.cum, self.q[:, 0]), np.interp(ss, self.cum, self.q[:, 1]),
                    np.interp(ss, self.cum, self.h)]
        return pts if s0 <= s1 else pts[::-1]


class Network:
    def __init__(self, cache, ter):
        table = pq.read_table(os.path.join(cache, "roads.parquet"))
        nt = pq.read_table(fetch_names(cache))
        names = dict(zip(nt.column("id").to_pylist(), nt.column("name").to_pylist()))
        runs = []
        for rid, g, st, cl, fl in zip(table.column("id").to_pylist(), shapely.from_wkb(table.column("geometry").to_pylist()),
                                      table.column("subtype").to_pylist(), table.column("class").to_pylist(),
                                      table.column("road_flags").to_pylist()):
            if st != "road" or g is None or g.geom_type != "LineString":
                continue
            cl = cl or "unknown"
            if cl not in bg.ROAD_WIDTH:
                continue
            for q, h, w in self.road_runs(g, cl, fl, ter):
                runs.append((q, h, cl, names.get(rid) or "", w))
        # Carrefours : un sommet partage par deux morceaux (ou une extremite) devient un noeud du graphe.
        count = {}
        keys = []
        for q, *_ in runs:
            k = [(int(round(x * 100.0)), int(round(y * 100.0))) for x, y in q]
            keys.append(k)
            for i, kk in enumerate(k):
                count[kk] = count.get(kk, 0) + (2 if i in (0, len(k) - 1) else 1)
        self.node_of, self.xy, self.adj, self.links = {}, [], [], []

        def node(kk):
            n = self.node_of.get(kk)
            if n is None:
                n = len(self.xy)
                self.node_of[kk] = n
                self.xy.append((kk[0] / 100.0, kk[1] / 100.0))
                self.adj.append([])
            return n

        for (q, h, cl, nm, w), k in zip(runs, keys):
            start = 0
            for i in range(1, len(k)):
                if count[k[i]] < 2:
                    continue
                link = Link(node(k[start]), node(k[i]), q[start:i + 1], h[start:i + 1], cl, nm, w)
                if link.length > 0.05:
                    idx = len(self.links)
                    self.links.append(link)
                    self.adj[link.a].append(idx)
                    self.adj[link.b].append(idx)
                start = i
        self.tree = shapely.STRtree([l.line for l in self.links])
        log(f"reseau : {len(self.xy)} carrefours, {len(self.links)} morceaux de rue")

    @staticmethod
    def road_runs(g, cl, fl, ter):
        """Meme decoupage et meme hauteur de chaussee que build_grenoble.build_roads (ponts compris, tunnels exclus)."""
        w, lift = bg.ROAD_WIDTH[cl], bg.ROAD_LIFT[cl]
        p = np.asarray(shapely.segmentize(bg.project_geom(g), 6.0).coords)[:, :2]
        if len(p) < 2:
            return
        dist = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))])
        if dist[-1] < 1.0:
            return
        frac = dist / dist[-1]
        tunnel = bg.range_mask(frac, fl, "is_tunnel") | bg.range_mask(frac, fl, "is_covered")
        bridge = bg.range_mask(frac, fl, "is_bridge")
        inside = (np.abs(p[:, 0]) < bg.CITY_HALF) & (np.abs(p[:, 1]) < bg.CITY_HALF)
        keep = inside & ~tunnel
        runs, start = [], None
        for k in range(len(p)):
            if keep[k] and start is None:
                start = k
            if (not keep[k] or k == len(p) - 1) and start is not None:
                end = k if keep[k] else k - 1
                if end > start:
                    runs.append((start, end))
                start = None
        for a, b in runs:
            q = p[a:b + 1]
            dq = dist[a:b + 1]
            br = bridge[a:b + 1]
            t = np.gradient(q, axis=0)
            t /= np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-9)
            nrm = np.stack([-t[:, 1], t[:, 0]], -1)
            left, right = q + nrm * w / 2, q - nrm * w / 2
            h = np.maximum.reduce([ter.height(q[:, 0], q[:, 1]), ter.height(left[:, 0], left[:, 1]),
                                   ter.height(right[:, 0], right[:, 1])]) + lift
            if br.any():
                k = 0
                while k < len(br):
                    if br[k]:
                        e = k
                        while e + 1 < len(br) and br[e + 1]:
                            e += 1
                        s0, s1 = max(k - 1, 0), min(e + 1, len(br) - 1)
                        span = np.interp(dq[k:e + 1], [dq[s0], dq[s1]], [h[s0], h[s1]])
                        surf = ter.height(q[k:e + 1, 0], q[k:e + 1, 1], surface=True) + lift
                        h[k:e + 1] = np.maximum(span, surf)
                        k = e + 1
                    else:
                        k += 1
            yield q, h, w

    def cost(self, link, preferred):
        f = COST.get(link.cls, 4.0)
        if link.name and link.name in preferred:
            f *= PREFERRED
        return f

    def snap(self, e, n, preferred, street=None):
        """(morceau, abscisse, distance) le plus proche de (e, n) : sur la rue nommee si elle est donnee, sinon sur une
        rue de la course a moins de SNAP_RADIUS, sinon sur la route la plus proche."""
        poi = Point(e, n)
        found = {}
        for i in self.tree.query(poi.buffer(SNAP_RADIUS * 2.0)):
            link = self.links[i]
            s = link.line.project(poi)
            d = link.line.interpolate(s).distance(poi)
            for group, ok in (("street", street is not None and link.name == street),
                              ("course", link.name in preferred and d <= SNAP_RADIUS),
                              ("any", d <= SNAP_RADIUS)):
                if not ok:
                    continue
                score = d + (6.0 * (COST.get(link.cls, 4.0) - 1.0) if group == "any" else 0.0)
                if group not in found or score < found[group][0]:
                    found[group] = (score, i, s, d)
        for group in ("street", "course", "any"):
            if group in found:
                if street is not None and group != "street":
                    log(f"    !! {street} introuvable pres de ({e}, {n})")
                return found[group][1], found[group][2], found[group][3]
        raise RuntimeError(f"aucune rue a moins de {SNAP_RADIUS:.0f} m de ({e}, {n})")

    def leg(self, frm, to, preferred, arrive_dir, want_arrive=0):
        """Plus court chemin d'un point cale a un autre. arrive_dir : sens (+1 de a vers b, -1 l'inverse) dans lequel
        on roulait en arrivant sur le morceau de depart, pour ne pas repartir en arriere ; want_arrive : sens voulu a
        l'arrivee (ligne du tour d'un circuit). Renvoie (points, noms, sens au depart, sens a l'arrivee)."""
        la, sa = frm
        lb, sb = to
        A, B = self.links[la], self.links[lb]
        fa, fb = self.cost(A, preferred), self.cost(B, preferred)
        pen_fwd = UTURN_PENALTY if arrive_dir == -1 else 0.0
        pen_back = UTURN_PENALTY if arrive_dir == 1 else 0.0
        best = None
        if la == lb and sb != sa:
            d = 1 if sb > sa else -1
            c = abs(sb - sa) * fa + (pen_fwd if d > 0 else pen_back)
            if want_arrive and want_arrive != d:
                c += UTURN_PENALTY
            best = (c, None)
        # Depart : vers b (sens +1) ou vers a (sens -1).
        dist = {A.b: (A.length - sa) * fa + pen_fwd, A.a: sa * fa + pen_back}
        prev = {A.b: ("start", +1), A.a: ("start", -1)}
        if A.a == A.b:
            dist = {A.a: min(dist.values())}
            prev = {A.a: ("start", +1 if dist[A.a] == (A.length - sa) * fa + pen_fwd else -1)}
        heap = [(c, nd) for nd, c in dist.items()]
        heapq.heapify(heap)
        # Arrivee par a (on roule alors de a vers b : sens +1) ou par b (sens -1).
        targets = {B.a: sb * fb + (UTURN_PENALTY if want_arrive == -1 else 0.0),
                   B.b: (B.length - sb) * fb + (UTURN_PENALTY if want_arrive == 1 else 0.0)}
        done = set()
        bound = best[0] if best else math.inf
        found = None
        while heap:
            c, nd = heapq.heappop(heap)
            if nd in done or c > dist.get(nd, math.inf) + 1e-9:
                continue
            done.add(nd)
            if c >= bound:
                break
            if nd in targets and c + targets[nd] < bound:
                bound = c + targets[nd]
                found = nd
            for li in self.adj[nd]:
                link = self.links[li]
                other = link.b if link.a == nd else link.a
                nc = c + link.length * self.cost(link, preferred)
                if nc < dist.get(other, math.inf):
                    dist[other] = nc
                    prev[other] = (li, nd)
                    heapq.heappush(heap, (nc, other))
        if found is None and best is None:
            raise RuntimeError("pas de chemin entre deux points de passage")
        if found is None or (best and best[0] <= bound):
            pts = A.piece(sa, sb)
            d = 1 if sb >= sa else -1
            return pts, [A.name] * len(pts), d, d
        # Remonter le chemin.
        chain = []
        nd = found
        while True:
            p = prev[nd]
            if p[0] == "start":
                first_dir = p[1]
                break
            li, frm_node = p
            chain.append((li, frm_node))
            nd = frm_node
        chain.reverse()
        pts_list, names = [], []
        first = A.piece(sa, A.length) if first_dir == 1 else A.piece(sa, 0.0)
        pts_list.append(first)
        names += [A.name] * len(first)
        for li, frm_node in chain:
            link = self.links[li]
            seg = link.piece(0.0, link.length) if link.a == frm_node else link.piece(link.length, 0.0)
            pts_list.append(seg)
            names += [link.name] * len(seg)
        last = B.piece(0.0, sb) if found == B.a else B.piece(B.length, sb)
        pts_list.append(last)
        names += [B.name] * len(last)
        return np.concatenate(pts_list), names, first_dir, (1 if found == B.a else -1)

    def route(self, via, preferred, closed=False):
        snaps = []
        for v in via:
            e, n = v[0], v[1]
            li, s, d = self.snap(e, n, preferred, v[2] if len(v) > 2 else None)
            if d > 60.0:
                log(f"    point ({e}, {n}) cale a {d:.0f} m sur {self.links[li].name or self.links[li].cls}")
            snaps.append((li, s))
        if closed:
            snaps.append(snaps[0])
        pts, names, arrive, depart = [], [], 0, 0
        for i in range(len(snaps) - 1):
            # Le dernier morceau d'une boucle revient sur la ligne de depart dans le sens du depart.
            want = depart if closed and i == len(snaps) - 2 else 0
            p, nm, d0, arrive = self.leg(snaps[i], snaps[i + 1], preferred, arrive, want)
            if i == 0:
                depart = d0
            if pts:
                p, nm = p[1:], nm[1:]
            pts.append(p)
            names += nm
        pts = np.concatenate(pts)
        keep = np.r_[True, np.linalg.norm(np.diff(pts[:, :2], axis=0), axis=1) > 0.05]
        pts = pts[keep]
        names = [n for n, k in zip(names, keep) if k]
        pts, names = remove_spurs(pts, names, closed)
        return pts, names, self.links[snaps[0][0]].w


def remove_spurs(pts, names, closed):
    """Enleve les allers-retours (un point de passage cale dans une rue voisine) : la ou le parcours repasse
    exactement sur ses pas, le bout d'impasse est coupe."""
    for _ in range(50):
        d = np.diff(pts[:, :2], axis=0)
        ang = np.degrees(np.arctan2(d[:, 1], d[:, 0]))
        turn = np.abs((np.diff(ang) + 180.0) % 360.0 - 180.0)
        cut = None
        for i in np.nonzero(turn > 150.0)[0] + 1:
            k = 1
            while i - k >= 0 and i + k < len(pts) and np.linalg.norm(pts[i - k, :2] - pts[i + k, :2]) < 2.0:
                k += 1
            k -= 1
            if k >= 1 and (not closed or (i - k > 0 and i + k < len(pts) - 1)):
                cut = (i - k, i + k)
                break
        if cut is None:
            break
        a, b = cut
        pts = np.vstack([pts[:a + 1], pts[b + 1:]])
        names = names[:a + 1] + names[b + 1:]
    return pts, names


# ---------------------------------------------------------------- controles

def write_png(path, rgb):
    """PNG sans dependance : rgb = tableau hauteur x largeur x 3 (uint8)."""
    import struct, zlib
    h, w, _ = rgb.shape
    raw = b"".join(b"\x00" + rgb[y].tobytes() for y in range(h))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def preview(path, net, pts, marks, size=1000):
    """Apercu d'un parcours : rues en gris, parcours en orange, depart en vert, checkpoints en bleu, demi-tours en rouge."""
    lo = pts[:, :2].min(axis=0) - 120.0
    hi = pts[:, :2].max(axis=0) + 120.0
    scale = (size - 1) / max(hi - lo)
    w, h = int((hi[0] - lo[0]) * scale) + 1, int((hi[1] - lo[1]) * scale) + 1
    img = np.full((h, w, 3), 18, np.uint8)

    def px(xy):
        return np.c_[(xy[:, 0] - lo[0]) * scale, (hi[1] - xy[:, 1]) * scale]

    def line(xy, color, thick):
        p = px(xy)
        for a, b in zip(p[:-1], p[1:]):
            n = int(max(abs(b - a))) + 2
            t = np.linspace(0.0, 1.0, n)[:, None]
            q = np.rint(a + (b - a) * t).astype(int)
            for dx in range(-(thick // 2), thick - thick // 2):
                for dy in range(-(thick // 2), thick - thick // 2):
                    x, y = q[:, 0] + dx, q[:, 1] + dy
                    ok = (x >= 0) & (x < w) & (y >= 0) & (y < h)
                    img[y[ok], x[ok]] = color

    def dot(xy, color, r):
        c = px(np.asarray([xy]))[0]
        yy, xx = np.mgrid[-r:r + 1, -r:r + 1]
        disc = xx * xx + yy * yy <= r * r
        x, y = (int(round(c[0])) + xx)[disc], (int(round(c[1])) + yy)[disc]
        ok = (x >= 0) & (x < w) & (y >= 0) & (y < h)
        img[y[ok], x[ok]] = color

    window = box(lo[0], lo[1], hi[0], hi[1])
    for i in net.tree.query(window):
        link = net.links[i]
        major = link.cls in ("motorway", "trunk", "primary", "secondary", "tertiary")
        line(link.q, (95, 95, 100) if major else (55, 55, 60), 2 if major else 1)
    line(pts[:, :2], (255, 140, 20), 3)
    for xy, kind in marks:
        dot(xy, {"start": (40, 230, 60), "cp": (60, 190, 255), "uturn": (255, 40, 40)}[kind], 7 if kind == "uturn" else 5)
    write_png(path, img)


def uturn_points(pts):
    d = np.diff(pts[:, :2], axis=0)
    ang = np.degrees(np.arctan2(d[:, 1], d[:, 0]))
    turn = np.abs((np.diff(ang) + 180.0) % 360.0 - 180.0)
    return [pts[i + 1, :2] for i in np.nonzero(turn > 150.0)[0]]


def cumulative(pts):
    return np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(pts[:, :2], axis=0), axis=1))])


def report(label, pts, names, closed):
    cum = cumulative(pts)
    seq = []
    for n in names:
        n = n or "(sans nom)"
        if not seq or seq[-1] != n:
            seq.append(n)
    uturns = len(uturn_points(pts))
    grade = 0.0
    step = 20.0
    for s in np.arange(0.0, cum[-1] - step, 10.0):
        z0, z1 = np.interp(s, cum, pts[:, 2]), np.interp(s + step, cum, pts[:, 2])
        grade = max(grade, abs(z1 - z0) / step)
    log(f"  {label} : {cum[-1]:.0f} m, {len(pts)} points, altitude {pts[:, 2].min():.0f}..{pts[:, 2].max():.0f} m, "
        f"pente max {grade * 100:.0f} %, demi-tours {uturns}{' (boucle)' if closed else ''}")
    log("    " + " > ".join(seq[:24]) + (" > ..." if len(seq) > 24 else ""))
    if closed and np.linalg.norm(pts[0, :2] - pts[-1, :2]) > 1.0:
        log("    !! boucle non fermee")
    return uturns


def checkpoints(cum, names, kind):
    L = float(cum[-1])
    n = max(3 if kind == "circuit" else 2, int(round(L / CHECKPOINT_SPACING)))
    ss = [L * (i + 1) / n for i in range(n)]
    streets = []
    for s in ss:
        i = int(np.clip(np.searchsorted(cum, s), 0, len(names) - 1))
        # Le nom le plus proche dans un rayon de 40 m, sinon vide.
        name = ""
        for j in sorted(range(len(names)), key=lambda j: abs(cum[j] - s)):
            if abs(cum[j] - s) > 40.0:
                break
            if names[j]:
                name = names[j]
                break
        streets.append(name)
    return [round(s, 1) for s in ss], streets


def pack(pts, z0):
    return [[round(float(x), 2), round(float(y), 2), round(float(z) - z0, 2)] for x, y, z in pts]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", default="cache")
    ap.add_argument("--out", required=True)
    ap.add_argument("--preview", help="dossier ou ecrire un apercu PNG de chaque parcours")
    a = ap.parse_args()
    if a.preview:
        os.makedirs(a.preview, exist_ok=True)

    def show(ident, pts, cps=()):
        if not a.preview:
            return
        cum = cumulative(pts)
        marks = [(pts[0, :2], "start")]
        marks += [(np.array([np.interp(s, cum, pts[:, 0]), np.interp(s, cum, pts[:, 1])]), "cp") for s in cps]
        marks += [(p, "uturn") for p in uturn_points(pts)]
        preview(os.path.join(a.preview, ident + ".png"), net, pts, marks)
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
    ter = bg.Terrain(dem, water)        # meme relief (et meme origine) que la carte
    net = Network(a.cache, ter)

    courses, loops, problems = [], [], 0
    log("courses :")
    for c in COURSES:
        closed = c["kind"] == "circuit"
        pts, names, width = net.route(c["via"], set(c["streets"]), closed)
        if c["kind"] == "drag":
            cum = cumulative(pts)
            if cum[-1] < DRAG_LENGTH:
                raise RuntimeError(f"{c['id']} : {cum[-1]:.0f} m seulement")
            end = np.array([np.interp(DRAG_LENGTH, cum, pts[:, k]) for k in range(3)])
            pts = np.vstack([pts[cum < DRAG_LENGTH], end])
            names = names[:len(pts)]
            straight = np.linalg.norm(pts[-1, :2] - pts[0, :2])
            log(f"  {c['id']} : {DRAG_LENGTH:.0f} m, ligne droite a {straight / DRAG_LENGTH * 100:.1f} %")
        else:
            problems += report(c["id"], pts, names, closed)
        cum = cumulative(pts)
        item = {"id": c["id"], "name": c["name"], "kind": c["kind"], "laps": c.get("laps", 1),
                "reward": c["reward"], "finishReward": c["finish"], "pace": c["pace"], "difficulty": c["difficulty"],
                "startWidth": width, "lengthM": round(float(cum[-1]), 1), "route": pack(pts, ter.z0)}
        if c["kind"] != "drag":
            item["checkpoints"], item["streets"] = checkpoints(cum, names, c["kind"])
        show(c["id"], pts, item.get("checkpoints", ()))
        courses.append(item)
    log("boucles des pilotes :")
    for l in LOOPS:
        pts, names, _ = net.route(l["via"], set(l["streets"]), True)
        problems += report(l["id"], pts, names, True)
        show("boucle-" + l["id"], pts)
        loops.append({"id": l["id"], "name": l["name"], "lengthM": round(float(cumulative(pts)[-1]), 1),
                      "route": pack(pts, ter.z0)})

    out = {
        "format": "NOSSEN Grenoble courses 1",
        "note": "metres est / nord depuis la place Victor-Hugo, hauteur de la chaussee au-dessus de l'origine de la carte ; "
                "route = points sur l'axe de la rue (6 m au plus entre deux), checkpoints = distances le long de la route "
                "(le dernier est l'arrivee, ou la ligne du tour d'un circuit) ; loops = boucles fermees des pilotes",
        "sources": "routes et noms des rues (c) contributeurs OpenStreetMap (ODbL) via Overture Maps Foundation "
                   "(transportation, release 2026-12-16.0) ; relief Copernicus DEM GLO-30",
        "courses": courses,
        "loops": loops,
    }
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out + ".part", "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, separators=(",", ":"))
    os.replace(a.out + ".part", a.out)
    log(f"ecrit {a.out} : {len(courses)} courses, {len(loops)} boucles ({os.path.getsize(a.out) // 1024} Ko)"
        + (f", {problems} demi-tours a verifier" if problems else ""))


if __name__ == "__main__":
    main()
