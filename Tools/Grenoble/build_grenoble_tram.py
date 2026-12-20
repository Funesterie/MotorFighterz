#!/usr/bin/env python3
"""Trams de Grenoble pour NOSSEN : les voies, les arrets et les lignes.

Ecrit Content/NossenData/Grenoble/grenoble_tram.json, lu par le jeu (AMFTramNetwork) a cote de grenoble.mfgeo.

Les lignes suivent les vraies voies : un plus court chemin sur le graphe des voies de tram (sans rebrousser ni
prendre un aiguillage a contresens) entre les arrets donnes plus bas, sur la voie de droite dans chaque sens. Les
arrets d'une ligne sont toutes les positions d'arret que ce chemin traverse. A chaque terminus, la rame va au bout de
la voie en impasse et repart en sens inverse (le conducteur change de cabine), comme les vraies.

Hauteurs : memes relief et chaussees que build_grenoble.py (les rails sont sur la chaussee, ou juste au-dessus du
relief sur les voies reservees).

Donnees : voies de tram et arrets (c) contributeurs OpenStreetMap (ODbL), via Overture Maps Foundation
(transportation et base, release 2026-12-16.0). Relief : Copernicus DEM GLO-30.

Usage :
  python build_grenoble_tram.py --cache cache --out ../../Content/NossenData/Grenoble/grenoble_tram.json
      [--preview apercu_tram.png] [--survey]
"""
import argparse, collections, heapq, json, math, os, sys

import numpy as np
import pyarrow.parquet as pq
import shapely
from shapely.geometry import box, LineString, Point

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_grenoble as bg

NETWORK_HALF = bg.TERRAIN_HALF      # tout le reseau (les terminus sont hors de la ville detaillee)
TRANSIT_CLASSES = ("stop_position", "platform", "railway_station", "railway_halt", "bus_stop", "bus_station")
STEP = 3.0              # un point tous les 3 m le long des voies
MAX_TURN_DEG = 40.0     # un aiguillage se prend en douceur : au-dela, c'est un rebroussement
STOP_SNAP_M = 3.0       # une position d'arret est un noeud de la voie
STATION_GAP_M = 60.0    # positions d'arret du meme nom plus proches que ca : le meme arret
TRAM_LENGTH_M = 43.0    # rame articulee a cinq caisses (le jeu lit cette valeur)
LIFT = 0.05             # rails au-dessus du relief hors chaussee
PLATFORM_OFFSET = 2.85  # axe de la voie -> milieu du quai (demi-rame 1,2 m, jeu, demi-quai 1,5 m)
PLATFORM_HEIGHT = 0.25
DWELL_S = 20.0          # arret a quai
LAYOVER_S = 150.0       # retournement au terminus
VMAX, ACCEL, BRAKE = 13.9, 1.1, 1.2     # 50 km/h, m/s2
CROSSING_CLASSES = ("motorway", "trunk", "primary", "secondary", "tertiary", "residential", "unclassified",
                    "living_street")

# Lignes : terminus (affiches sur les rames) et arrets de passage (noms OpenStreetMap), du premier terminus au
# second. Un arret peut etre (nom, (est, nord)) pour designer un quai precis.
LINES = [
    dict(ref="A", color="#3376B8", headway=300,
         termini=("Fontaine La Poya", "Pont-de-Claix L'Étoile"),
         stops=["La Poya", "Berriat - Le Magasin", "Grenoble - Gares", "Victor Hugo",
                "Hubert Dubedout - Maison du tourisme", "Verdun-Préfecture", "Chavant", "Albert 1er de Belgique",
                "MC2 - Maison de la Culture", "Grand'place", "Pôle Sud - Alpexpo", "Surieux", "Échirolles - Gare",
                "Denis Papin", "L'Étoile"]),
    dict(ref="B", color="#479A45", headway=300,
         termini=("Grenoble Oxford", "Gières Plaine des Sports"),
         stops=["Oxford", "Cité Internationale", "Palais de Justice – Gare", "Grenoble - Gares", "Victor Hugo",
                "Hubert Dubedout - Maison du tourisme", "Notre-Dame - Musée", "Île Verte", "Grand Sablon",
                "Gabriel Fauré - MUSE", "Université - Bibliothèques", "Université - Condillac",
                "Mayencin - Champ Roman", "Gières - Gare - Universités", "Plaine des Sports"]),
    dict(ref="C", color="#C20078", headway=360,
         termini=("Seyssins Le Prisme", "SMH Condillac - Universités"),
         stops=["Le Prisme", "Seyssinet Pariset - Hôtel de Ville", "Vallier - Catane", "Vallier - Libération",
                "Foch - Ferrié", "Gustave Rivet", "Grenoble - Hôtel de Ville", "Flandrin - Valmy",
                "Neyrpic - Belledonne", "Université - Condillac"]),
    dict(ref="D", color="#DE9917", headway=480,
         termini=("SMH Étienne Grappe", "SMH Les Taillées - Universités"),
         # Terminus : la voie en impasse a l'ouest de la station (quai de la D), pas les quais de la B et de la C.
         stops=["Étienne Grappe", "Édouard Vaillant", "Maison Communale",
                ("Université - Les Taillées", (2619.0, 456.0))]),
    dict(ref="E", color="#533786", headway=360,
         termini=("Grenoble Louise Michel", "Le Fontanil Palluel"),
         stops=["Louise Michel", "Alliés", "Vallier - Libération", "Estacade - Condorcet", "Alsace - Lorraine",
                "Annie Fratellini - Esplanade", "Saint-Martin-le-Vinoux - Hôtel de Ville", "Néron", "Karben",
                "Palluel"]),
]


def log(*a):
    print(*a, flush=True)


# ---------------------------------------------------------------- donnees

def fetch_transit(cache):
    """Voies ferrees (segments rail) et infrastructure de transport en commun, telechargees une fois dans le cache."""
    want = {
        "rails": ("transportation", "segment",
                  {"id": "id", "geometry": "geometry", "class": "class", "name": ("names", "primary"),
                   "rail_flags": "rail_flags", "level_rules": "level_rules", "connectors": "connectors"},
                  lambda ds: ds.field("subtype") == "rail"),
        "transit": ("base", "infrastructure",
                    {"id": "id", "geometry": "geometry", "subtype": "subtype", "class": "class",
                     "name": ("names", "primary"), "source_tags": "source_tags", "level": "level"},
                    lambda ds: ((ds.field("subtype") == "transit") & ds.field("class").isin(list(TRANSIT_CLASSES)))
                    | ((ds.field("subtype") == "transportation") & (ds.field("class") == "crossing"))),
    }
    paths = {k: os.path.join(cache, k + ".parquet") for k in want}
    missing = [k for k in want if not os.path.exists(paths[k])]
    if missing:
        import pyarrow.dataset as ds, pyarrow.fs as pafs
        proxy = os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy")
        fs = pafs.S3FileSystem(anonymous=True, region="us-west-2", proxy_options=proxy) if proxy else \
            pafs.S3FileSystem(anonymous=True, region="us-west-2")
        W, S, E, N = bg.lonlat_bounds(NETWORK_HALF + 200.0)
        b = lambda k: ds.field(("bbox", k))
        inbox = (b("xmin") < E) & (b("xmax") > W) & (b("ymin") < N) & (b("ymax") > S)
        for key in missing:
            theme, typ, cols, extra = want[key]
            log("telechargement Overture", theme, typ)
            d = ds.dataset(f"overturemaps-us-west-2/{bg.OVERTURE_RELEASE}/theme={theme}/type={typ}/",
                           filesystem=fs, format="parquet")
            t = d.to_table(columns={k: ds.field(v) if isinstance(v, str) else ds.field(*v) for k, v in cols.items()},
                           filter=inbox & extra(ds))
            pq.write_table(t, paths[key] + ".part")
            os.replace(paths[key] + ".part", paths[key])
            log(" ", t.num_rows, "elements")
    return paths


# ---------------------------------------------------------------- graphe des voies

def unit(v):
    n = np.linalg.norm(v)
    return v / n if n > 1e-9 else np.array([1.0, 0.0])


class Link:
    """Voie entre deux noeuds (aiguillage, croisement, extremite) : polyligne dense (est, nord) et ses marques."""
    __slots__ = ("a", "b", "q", "tunnel", "bridge", "cum", "length", "line")

    def __init__(self, a, b, q, tunnel, bridge):
        self.a, self.b, self.q = a, b, q
        self.tunnel, self.bridge = tunnel.astype(float), bridge.astype(float)
        self.cum = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))])
        self.length = float(self.cum[-1])
        self.line = LineString(q)

    def at(self, s):
        return np.array([np.interp(s, self.cum, self.q[:, 0]), np.interp(s, self.cum, self.q[:, 1])])

    def tangent(self, s):
        """Direction de a vers b a l'abscisse s, moyennee sur 4 m."""
        lo, hi = max(s - 2.0, 0.0), min(s + 2.0, self.length)
        if hi - lo < 1e-3:
            lo, hi = 0.0, self.length
        return unit(self.at(hi) - self.at(lo))

    def leaving(self, d):
        """Direction de depart quand on entre dans la voie par son extremite (sens d : +1 de a vers b)."""
        return self.tangent(0.0) if d > 0 else -self.tangent(self.length)

    def arriving(self, d):
        """Direction d'arrivee a l'extremite de sortie (sens d)."""
        return self.tangent(self.length) if d > 0 else -self.tangent(0.0)

    def piece(self, s0, s1):
        """Points, tunnel et pont de s0 a s1 (s1 < s0 : a l'envers), extremites interpolees."""
        lo, hi = (s0, s1) if s0 <= s1 else (s1, s0)
        lo, hi = float(np.clip(lo, 0.0, self.length)), float(np.clip(hi, 0.0, self.length))
        inner = np.nonzero((self.cum > lo + 1e-6) & (self.cum < hi - 1e-6))[0]
        ss = np.concatenate([[lo], self.cum[inner], [hi]])
        pts = np.c_[np.interp(ss, self.cum, self.q[:, 0]), np.interp(ss, self.cum, self.q[:, 1])]
        tun = np.interp(ss, self.cum, self.tunnel)
        bri = np.interp(ss, self.cum, self.bridge)
        if s0 > s1:
            pts, tun, bri = pts[::-1], tun[::-1], bri[::-1]
        return pts, tun, bri


class Tracks:
    def __init__(self, rails_path):
        t = pq.read_table(rails_path)
        segs = []
        for g, cl, fl in zip(shapely.from_wkb(t.column("geometry").to_pylist()), t.column("class").to_pylist(),
                             t.column("rail_flags").to_pylist()):
            if cl != "tram" or g is None or g.geom_type != "LineString":
                continue
            raw = np.asarray(bg.project_geom(g).coords)[:, :2]
            if len(raw) < 2:
                continue
            segs.append((raw, fl))
        # Noeuds : un sommet partage par deux voies, ou une extremite.
        count = collections.Counter()
        for raw, _ in segs:
            keys = [(int(round(x * 100.0)), int(round(y * 100.0))) for x, y in raw]
            for i, k in enumerate(keys):
                count[k] += 2 if i in (0, len(keys) - 1) else 1
        nodes = {k for k, c in count.items() if c >= 2}
        self.node_of, self.xy, self.adj, self.links = {}, [], [], []

        def node(k):
            n = self.node_of.get(k)
            if n is None:
                n = len(self.xy)
                self.node_of[k] = n
                self.xy.append(np.array([k[0] / 100.0, k[1] / 100.0]))
                self.adj.append([])
            return n

        for raw, fl in segs:
            dense = np.asarray(shapely.segmentize(LineString(raw), STEP).coords)[:, :2]
            dist = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(dense, axis=0), axis=1))])
            if dist[-1] < 0.05:
                continue
            frac = dist / dist[-1]
            tunnel = bg.range_mask(frac, fl, "is_tunnel")
            bridge = bg.range_mask(frac, fl, "is_bridge")
            keys = [(int(round(x * 100.0)), int(round(y * 100.0))) for x, y in dense]
            start = 0
            for i in range(1, len(dense)):
                if keys[i] not in nodes and i != len(dense) - 1:
                    continue
                if dist[i] - dist[start] > 0.05:
                    link = Link(node(keys[start]), node(keys[i]), dense[start:i + 1], tunnel[start:i + 1],
                                bridge[start:i + 1])
                    self.adj[link.a].append(len(self.links))
                    if link.b != link.a:
                        self.adj[link.b].append(len(self.links))
                    self.links.append(link)
                start = i
        self.tree = shapely.STRtree([l.line for l in self.links])
        log(f"voies de tram : {len(self.links)} troncons, {len(self.xy)} noeuds, "
            f"{sum(l.length for l in self.links) / 1000:.1f} km")

    def snap(self, x, y):
        """(troncon, abscisse, distance) le plus proche."""
        p = Point(x, y)
        best = None
        for i in self.tree.query(p.buffer(25.0)):
            link = self.links[i]
            s = link.line.project(p)
            d = link.line.interpolate(s).distance(p)
            if best is None or d < best[2]:
                best = (int(i), float(s), float(d))
        return best

    def route(self, start, goal, start_dirs=(1, -1)):
        """Plus court chemin de start = (troncon, abscisse) a goal, sans rebrousser ni virer de plus de MAX_TURN_DEG
        a un noeud. Renvoie (liste de (troncon, sens, s_debut, s_fin), cout, sens d'arrivee) ou None."""
        L0, s0 = start
        Lg, sg = goal
        cos_max = math.cos(math.radians(MAX_TURN_DEG))
        best = None
        for d in start_dirs:
            if L0 == Lg and (sg - s0) * d >= 0:
                c = abs(sg - s0)
                if best is None or c < best[1]:
                    best = ([(L0, d, s0, sg)], c, d)
        dist, prev, heap = {}, {}, []
        for d in start_dirs:
            link = self.links[L0]
            c = (link.length - s0) if d > 0 else s0
            dist[(L0, d)] = c
            prev[(L0, d)] = None
            heap.append((c, L0, d))
        heapq.heapify(heap)
        goal_from = None
        while heap:
            c, li, d = heapq.heappop(heap)
            if c > dist.get((li, d), math.inf) + 1e-9:
                continue
            if best is not None and c >= best[1]:
                break
            link = self.links[li]
            nd = link.b if d > 0 else link.a
            t_in = link.arriving(d)
            for lj in self.adj[nd]:
                other = self.links[lj]
                for d2 in ((1,) if other.a == nd else ()) + ((-1,) if other.b == nd else ()):
                    if lj == li and d2 == -d:
                        continue
                    if float(np.dot(t_in, other.leaving(d2))) < cos_max:
                        continue
                    if lj == Lg:
                        cg = c + (sg if d2 > 0 else other.length - sg)
                        if best is None or cg < best[1]:
                            best = (None, cg, d2)
                            goal_from = ((li, d), (lj, d2))
                    nc = c + other.length
                    if nc < dist.get((lj, d2), math.inf):
                        dist[(lj, d2)] = nc
                        prev[(lj, d2)] = (li, d)
                        heapq.heappush(heap, (nc, lj, d2))
        if best is None:
            return None
        if best[0] is not None:
            return best
        (li, d), (lj, d2) = goal_from
        chain = [(lj, d2)]
        state = (li, d)
        while state is not None:
            chain.append(state)
            state = prev[state]
        chain.reverse()
        out = []
        for k, (li, d) in enumerate(chain):
            link = self.links[li]
            a = s0 if k == 0 else (0.0 if d > 0 else link.length)
            b = sg if k == len(chain) - 1 else (link.length if d > 0 else 0.0)
            out.append((li, d, a, b))
        return out, best[1], best[2]

    def to_dead_end(self, start, start_dirs, max_cost=450.0):
        """Plus court chemin vers le bout d'une voie en impasse (voie de retournement d'un terminus), en avancant
        seulement. Renvoie la liste des troncons parcourus ou None (terminus en boucle)."""
        L0, s0 = start
        cos_max = math.cos(math.radians(MAX_TURN_DEG))
        dist, prev, heap = {}, {}, []
        for d in start_dirs:
            link = self.links[L0]
            c = (link.length - s0) if d > 0 else s0
            dist[(L0, d)] = c
            prev[(L0, d)] = None
            heap.append((c, L0, d))
        heapq.heapify(heap)
        while heap:
            c, li, d = heapq.heappop(heap)
            if c > dist.get((li, d), math.inf) + 1e-9 or c > max_cost:
                continue
            link = self.links[li]
            nd = link.b if d > 0 else link.a
            if len(self.adj[nd]) == 1:
                chain, state = [], (li, d)
                while state is not None:
                    chain.append(state)
                    state = prev[state]
                chain.reverse()
                out = []
                for k, (lj, dj) in enumerate(chain):
                    other = self.links[lj]
                    a = s0 if k == 0 else (0.0 if dj > 0 else other.length)
                    out.append((lj, dj, a, other.length if dj > 0 else 0.0))
                return out
            t_in = link.arriving(d)
            for lj in self.adj[nd]:
                other = self.links[lj]
                for d2 in ((1,) if other.a == nd else ()) + ((-1,) if other.b == nd else ()):
                    if lj == li and d2 == -d:
                        continue
                    if float(np.dot(t_in, other.leaving(d2))) < cos_max:
                        continue
                    nc = c + other.length
                    if nc < dist.get((lj, d2), math.inf):
                        dist[(lj, d2)] = nc
                        prev[(lj, d2)] = (li, d)
                        heapq.heappush(heap, (nc, lj, d2))
        return None

    def geometry(self, legs):
        pts, tun, bri = [], [], []
        for li, d, a, b in legs:
            p, t, r = self.links[li].piece(a, b)
            if pts:
                p, t, r = p[1:], t[1:], r[1:]
            pts.append(p); tun.append(t); bri.append(r)
        return np.concatenate(pts), np.concatenate(tun), np.concatenate(bri)


# ---------------------------------------------------------------- arrets

class Station:
    """Positions d'arret du meme nom, a moins de STATION_GAP_M les unes des autres."""
    def __init__(self, name):
        self.name = name
        self.positions = []      # (x, y, troncon, abscisse)

    @property
    def centre(self):
        return np.mean([[p[0], p[1]] for p in self.positions], axis=0)


def load_stations(transit_path, tracks):
    rows = pq.read_table(transit_path).to_pylist()
    by_name = collections.defaultdict(list)
    far = 0
    for r in rows:
        tags = dict(r["source_tags"] or [])
        if r["class"] != "stop_position" or not (tags.get("tram") == "yes" or tags.get("railway") == "tram_stop"):
            continue
        c = bg.project_geom(shapely.from_wkb(r["geometry"])).centroid
        snap = tracks.snap(c.x, c.y)
        if snap is None or snap[2] > STOP_SNAP_M:
            far += 1
            continue
        name = (r["name"] or "").strip()
        placed = False
        for st in by_name[name]:
            if min(math.hypot(p[0] - c.x, p[1] - c.y) for p in st.positions) < STATION_GAP_M:
                st.positions.append((c.x, c.y, snap[0], snap[1]))
                placed = True
                break
        if not placed:
            st = Station(name)
            st.positions.append((c.x, c.y, snap[0], snap[1]))
            by_name[name].append(st)
    n = sum(len(v) for v in by_name.values())
    log(f"arrets de tram : {n} quais pour {len(by_name)} noms" + (f" ({far} positions loin des voies, ignorees)" if far else ""))
    return by_name


# ---------------------------------------------------------------- lignes

def stop_spec(s):
    """Un arret de la liste : nom, ou (nom, (est, nord)) pour designer un quai precis."""
    return (s, None) if isinstance(s, str) else (s[0], s[1])


def candidates(by_name, name, hint):
    if name not in by_name:
        raise RuntimeError(f"arret inconnu : {name}")
    pos = [p for st in by_name[name] for p in st.positions]
    if hint is not None:
        return [min(pos, key=lambda p: math.hypot(p[0] - hint[0], p[1] - hint[1]))]
    return pos


def direction_on(tracks, pos, v):
    """Sens de parcours (+1 de a vers b, -1) de la voie d'une position d'arret pour avancer dans la direction v."""
    return 1 if float(np.dot(tracks.links[pos[2]].tangent(pos[3]), v)) >= 0 else -1


def next_stop(tracks, cur, dirs, cands):
    """Le quai suivant : parmi ceux qu'on atteint sans rebrousser, les moins chers (a 60 m pres), puis le plus a droite
    de la marche (on roule a droite). Renvoie (position, (troncons, cout, sens d'arrivee)) ou (None, None)."""
    found = []
    for p in cands:
        r = tracks.route(cur, (p[2], p[3]), dirs)
        if r is not None:
            found.append((r[1], p, r))
    if not found:
        return None, None
    cmin = min(f[0] for f in found)
    near = [f for f in found if f[0] <= cmin + 60.0]
    c = np.mean([[f[1][0], f[1][1]] for f in near], axis=0)

    def right(f):
        t = tracks.links[f[1][2]].tangent(f[1][3]) * f[2][2]
        return float(np.dot(np.array([f[1][0], f[1][1]]) - c, np.array([t[1], -t[0]])))
    best = max(near, key=right)
    return best[1], best[2]


def run_stops(tracks, start, dirs, stop_cands, label):
    """Chemin depuis start = (troncon, abscisse) par les arrets donnes (quais candidats de chacun), sans jamais repartir
    en arriere. Renvoie (troncons, quais choisis, sens d'arrivee)."""
    legs, chosen, cur = [], [], start
    for cands in stop_cands:
        p, r = next_stop(tracks, cur, dirs, cands)
        if p is None:
            here = tracks.links[cur[0]].at(cur[1])
            raise RuntimeError(f"{label} : pas de chemin de ({here[0]:.0f}, {here[1]:.0f}) vers le quai "
                               f"({cands[0][0]:.0f}, {cands[0][1]:.0f})")
        if os.environ.get("TRAM_DEBUG"):
            here = tracks.links[cur[0]].at(cur[1])
            log(f"    ({here[0]:.0f}, {here[1]:.0f}) L{cur[0]} sens {dirs} -> ({p[0]:.0f}, {p[1]:.0f}) L{p[2]}@{p[3]:.0f} : "
                f"{r[1]:.0f} m, arrivee {r[2]}")
        legs += r[0]
        chosen.append(p)
        dirs = (r[2],)
        cur = (p[2], p[3])
    return legs, chosen, dirs[0]


def terminus(tracks, pos, arrive_dir):
    """Retournement : la rame continue jusqu'au bout de la voie en impasse, le conducteur change de cabine et elle
    repart en sens inverse. Renvoie (troncons jusqu'au bout, point et sens du depart). Terminus en boucle : rien a
    ajouter, elle repart dans le meme sens."""
    tail = tracks.to_dead_end((pos[2], pos[3]), (arrive_dir,))
    if tail is None:
        return [], (pos[2], pos[3]), (arrive_dir,)
    li, d, a, b = tail[-1]
    return tail, (li, b), (-d,)


def build_line(spec, tracks, by_name):
    """Les deux sens d'une ligne. Chaque terminus est un retournement au bout de sa voie en impasse (le conducteur
    change de cabine) ; un terminus en boucle se fait sans changer de sens.
    Renvoie (troncons aller, troncons retour, retournement au 2e terminus, au 1er)."""
    specs = [stop_spec(s) for s in spec["stops"]]
    names = [n for n, _ in specs]
    cands = [candidates(by_name, n, h) for n, h in specs]
    label = f"ligne {spec['ref']}"
    # Depart provisoire au premier terminus, sur la voie qui mene au deuxieme arret.
    c0 = np.mean([[p[0], p[1]] for p in cands[0]], axis=0)
    v0 = unit(np.mean([[p[0], p[1]] for p in cands[1]], axis=0) - c0)
    order = sorted(cands[0], key=lambda p: -float(np.dot(np.array([p[0], p[1]]) - c0, np.array([v0[1], -v0[0]]))))
    chosen1 = None
    for p in order:
        try:
            _, chosen1, end1 = run_stops(tracks, (p[2], p[3]), (direction_on(tracks, p, v0),), cands[1:], label)
            break
        except RuntimeError:
            continue
    if chosen1 is None:
        raise RuntimeError(f"{label} : aucun depart possible de {names[0]}")
    tail_t, start2, dirs2 = terminus(tracks, chosen1[-1], end1)
    legs2, chosen2, end2 = run_stops(tracks, start2, dirs2, cands[-2::-1], label + " (retour)")
    tail_s, start1, dirs1 = terminus(tracks, chosen2[-1], end2)
    # Aller definitif : depuis le retournement du premier terminus, par les memes quais.
    legs1, _, end1b = run_stops(tracks, start1, dirs1, [[p] for p in chosen1], label)
    if end1b != end1:
        raise RuntimeError(f"{label} : l'aller arrive a contresens au terminus {names[-1]}")
    for nm, tail in ((names[-1], tail_t), (names[0], tail_s)):
        if not tail:
            log(f"  {spec['ref']} : terminus {nm} en boucle")
    return legs1 + tail_t, legs2 + tail_s, bool(tail_t), bool(tail_s)


def stops_on(tracks, legs, by_name):
    """Positions d'arret traversees par le chemin, dans l'ordre : (abscisse, nom, position)."""
    on_link = collections.defaultdict(list)
    for name, sts in by_name.items():
        for st in sts:
            for p in st.positions:
                on_link[p[2]].append((p[3], name, p))
    out, s_acc = [], 0.0
    for li, d, a, b in legs:
        lo, hi = min(a, b), max(a, b)
        for s, name, p in on_link.get(li, ()):
            if lo - 0.5 <= s <= hi + 0.5:
                out.append((s_acc + abs(s - a), name, p))
        s_acc += abs(b - a)
    out.sort(key=lambda o: o[0])
    dedup = []
    for o in out:
        if dedup and dedup[-1][1] == o[1] and o[0] - dedup[-1][0] < 150.0:
            continue
        dedup.append(o)
    return dedup, s_acc


def turn_rules(stops, turns, total):
    """Aux terminus : a l'arrivee, le dernier quai du terminus avant le retournement (sauf a moins de 60 m, ou la rame
    attend deja a quai pendant le retournement) ; au depart, le premier quai du terminus seulement si la rame doit
    encore rouler pour l'atteindre (au-dela de sa longueur). turns : [(abscisse, nom du terminus, retournement ?)]."""
    drop = set()
    for f, tname, fold in turns:
        before = [i for i, o in enumerate(stops) if o[1] == tname and (f - o[0]) % total <= 300.0]
        if before:
            last = min(before, key=lambda i: (f - stops[i][0]) % total)
            for i in before:
                if i != last or (fold and (f - stops[i][0]) % total < 60.0):
                    drop.add(i)
        after = sorted((i for i, o in enumerate(stops) if o[1] == tname and 0.0 < (o[0] - f) % total <= 300.0),
                       key=lambda i: (stops[i][0] - f) % total)
        for k, i in enumerate(after):
            if k > 0 or not fold or (stops[i][0] - f) % total <= TRAM_LENGTH_M + 5.0:
                drop.add(i)
    return [o for i, o in enumerate(stops) if i not in drop]


def uturns(pts):
    d = np.diff(pts, axis=0)
    keep = np.linalg.norm(d, axis=1) > 0.05
    d = d[keep]
    ang = np.degrees(np.arctan2(d[:, 1], d[:, 0]))
    turn = np.abs((np.diff(ang) + 180.0) % 360.0 - 180.0)
    return int((turn > 150.0).sum())


def runs_of(mask):
    """Morceaux (debut, fin inclus) ou le masque est vrai."""
    out, k = [], 0
    while k < len(mask):
        if mask[k]:
            e = k
            while e + 1 < len(mask) and mask[e + 1]:
                e += 1
            out.append((k, e))
            k = e + 1
        else:
            k += 1
    return out


def cumulative(pts):
    return np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(pts[:, :2], axis=0), axis=1))])


def tangent_at(pts, cum, s, span=3.0):
    lo, hi = max(s - span, 0.0), min(s + span, cum[-1])
    a = np.array([np.interp(lo, cum, pts[:, 0]), np.interp(lo, cum, pts[:, 1])])
    b = np.array([np.interp(hi, cum, pts[:, 0]), np.interp(hi, cum, pts[:, 1])])
    return unit(b - a)


# ---------------------------------------------------------------- hauteurs

class Ground:
    """Sol de la carte : relief, ou chaussee la ou une route passe (memes morceaux et memes hauteurs que le maillage
    de build_grenoble.py, ponts compris)."""
    def __init__(self, cache, ter):
        import build_grenoble_courses as bc
        table = pq.read_table(os.path.join(cache, "roads.parquet"))
        self.ter = ter
        self.runs, polys, lines = [], [], []
        for g, st, cl, fl in zip(shapely.from_wkb(table.column("geometry").to_pylist()), table.column("subtype").to_pylist(),
                                 table.column("class").to_pylist(), table.column("road_flags").to_pylist()):
            if st != "road" or g is None or g.geom_type != "LineString":
                continue
            cl = cl or "unknown"
            if cl not in bg.ROAD_WIDTH:
                continue
            for q, h, w in bc.Network.road_runs(g, cl, fl, ter):
                line = LineString(q)
                self.runs.append((line, cumulative(q), h, w, cl))
                polys.append(line.buffer(w / 2.0, quad_segs=4))
                lines.append(line)
        self.tree = shapely.STRtree(polys)
        self.line_tree = shapely.STRtree(lines)
        log(f"chaussees de la carte : {len(self.runs)} morceaux")

    def roads_at(self, x, y):
        """Pour chaque point, les hauteurs des chaussees qui le couvrent."""
        pts = shapely.points(x, y)
        out = [[] for _ in range(len(pts))]
        if len(pts) == 0:
            return out
        pi, ri = self.tree.query(pts, predicate="intersects")
        for k, r in zip(pi, ri):
            line, cum, h = self.runs[r][:3]
            out[k].append(float(np.interp(line.project(pts[k]), cum, h)))
        return out

    def surface(self, x, y):
        """Hauteur du dessus visible : la plus haute chaussee proche du relief, sinon le relief."""
        terr = self.ter.height(x, y)
        z = terr.copy()
        for k, hs in enumerate(self.roads_at(x, y)):
            hs = [h for h in hs if terr[k] - 0.5 <= h <= terr[k] + 1.5]
            if hs:
                z[k] = max(z[k], max(hs))
        return z

    def track_z(self, pts, bridge, tunnel):
        """Hauteur des rails le long d'une polyligne : la chaussee s'il y en a une a cette hauteur, sinon 5 cm au-dessus
        du relief ; un pont est droit d'une rive a l'autre ; un tunnel aussi (la rame y est cachee)."""
        x, y = pts[:, 0], pts[:, 1]
        cum = cumulative(pts)
        terr = self.ter.height(x, y)
        roads = self.roads_at(x, y)
        z = terr + LIFT
        for k in range(len(z)):
            hs = [h for h in roads[k] if terr[k] - 0.5 <= h <= terr[k] + 1.5]
            if hs:
                z[k] = max(z[k], max(hs))
        for k0, k1 in runs_of(bridge > 0.5):
            s0, s1 = max(k0 - 1, 0), min(k1 + 1, len(z) - 1)
            span = np.interp(cum[k0:k1 + 1], [cum[s0], cum[s1]], [z[s0], z[s1]])
            deck = np.maximum(span, self.ter.height(x[k0:k1 + 1], y[k0:k1 + 1], surface=True) + 0.3)
            for k in range(k0, k1 + 1):
                hs = [h for h in roads[k] if abs(h - deck[k - k0]) < 2.5]
                if hs:
                    deck[k - k0] = max(deck[k - k0], max(hs))
            z[k0:k1 + 1] = deck
        tun = tunnel > 0.5
        for k0, k1 in runs_of(tun):
            s0, s1 = max(k0 - 1, 0), min(k1 + 1, len(z) - 1)
            z[k0:k1 + 1] = np.interp(cum[k0:k1 + 1], [cum[s0], cum[s1]], [z[s0], z[s1]])
        if len(z) >= 3:     # lissage leger : pas de marche aux bords des chaussees
            zs = z.copy()
            zs[1:-1] = (z[:-2] + z[1:-1] + z[2:]) / 3.0
            z = np.maximum(zs, z - 0.03)
        covered = np.array([any(abs(h - z[k]) < 0.6 for h in roads[k]) for k in range(len(z))])
        return z, covered

    def crossings(self, pts, z):
        """Abscisses des passages a niveau : la ligne coupe franchement l'axe d'une rue ouverte aux voitures, a la
        hauteur des rails (pas les rues pietonnes ni les voies de service)."""
        path = LineString(pts[:, :2])
        cum = cumulative(pts)
        out = []
        for r in self.line_tree.query(path, predicate="intersects"):
            line, rcum, h, w, cl = self.runs[r]
            if cl not in CROSSING_CLASSES:
                continue
            inter = path.intersection(line)
            for P in getattr(inter, "geoms", [inter]):
                if P.is_empty or P.geom_type != "Point":
                    continue
                s = path.project(P)
                sr = line.project(P)
                if abs(float(np.interp(sr, rcum, h)) - float(np.interp(s, cum, z))) > 1.0:
                    continue
                q = np.asarray(line.coords)
                t2 = tangent_at(q, rcum, sr)
                if abs(float(np.dot(tangent_at(pts, cum, s), t2))) > math.cos(math.radians(25.0)):
                    continue
                out.append(float(s))
        out.sort()
        dedup = []
        for s in out:
            if not dedup or s - dedup[-1] > 25.0:
                dedup.append(s)
        return dedup


# ---------------------------------------------------------------- quais

def load_platforms(transit_path):
    """Quais de tram dessines dans OpenStreetMap (pour savoir de quel cote de la voie est le quai)."""
    out = []
    for r in pq.read_table(transit_path).to_pylist():
        tags = dict(r["source_tags"] or [])
        if r["class"] != "platform" or not (tags.get("tram") == "yes" or tags.get("railway") == "platform"):
            continue
        g = bg.project_geom(shapely.from_wkb(r["geometry"]))
        if not g.is_empty:
            out.append(g)
    return out, shapely.STRtree(out) if out else None


def platform_side(plats, tree, p, t):
    """+1 si le quai est a gauche de la marche, -1 a droite (par defaut, on descend a droite)."""
    if tree is None:
        return -1
    pt = Point(p)
    best = None
    for i in tree.query(pt.buffer(12.0)):
        g = plats[i]
        d = g.distance(pt)
        if d <= 12.0 and (best is None or d < best[0]):
            q = np.asarray(shapely.shortest_line(g, pt).coords)[0] if d > 0.05 else np.array([g.centroid.x, g.centroid.y])
            best = (d, q[:2])
    if best is None:
        return -1
    off = best[1] - np.asarray(p)
    side = t[0] * off[1] - t[1] * off[0]
    return 1 if side > 0 else -1


# ---------------------------------------------------------------- apercu

def preview(path, ground, tracks, lines_out, stations, size=1600):
    """Apercu de la ville : rues en gris, voies en gris clair, lignes en couleur, quais en blanc, passages a niveau en
    rouge (PNG sans dependance)."""
    import build_grenoble_courses as bc
    half = bg.CITY_HALF
    scale = (size - 1) / (2 * half)
    img = np.full((size, size, 3), 14, np.uint8)

    def px(xy):
        return np.c_[(xy[:, 0] + half) * scale, (half - xy[:, 1]) * scale]

    def line(xy, color, thick):
        p = px(np.asarray(xy))
        for a, b in zip(p[:-1], p[1:]):
            n = int(max(abs(b - a))) + 2
            t = np.linspace(0.0, 1.0, n)[:, None]
            q = np.rint(a + (b - a) * t).astype(int)
            for dx in range(-(thick // 2), thick - thick // 2):
                for dy in range(-(thick // 2), thick - thick // 2):
                    x, y = q[:, 0] + dx, q[:, 1] + dy
                    ok = (x >= 0) & (x < size) & (y >= 0) & (y < size)
                    img[y[ok], x[ok]] = color

    def dot(xy, color, r):
        c = px(np.asarray([xy]))[0]
        yy, xx = np.mgrid[-r:r + 1, -r:r + 1]
        disc = xx * xx + yy * yy <= r * r
        x, y = (int(round(c[0])) + xx)[disc], (int(round(c[1])) + yy)[disc]
        ok = (x >= 0) & (x < size) & (y >= 0) & (y < size)
        img[y[ok], x[ok]] = color

    for ln, *_ in ground.runs:
        line(np.asarray(ln.coords), (48, 48, 52), 1)
    for l in tracks.links:
        line(l.q, (120, 120, 120), 1)
    for item in lines_out:
        c = item["color"].lstrip("#")
        rgb = tuple(int(c[i:i + 2], 16) for i in (0, 2, 4))
        pts = np.asarray(item["path"])[:, :2]
        line(pts, rgb, 3)
        cum = cumulative(pts)
        for s in item["crossings"]:
            dot((np.interp(s, cum, pts[:, 0]), np.interp(s, cum, pts[:, 1])), (255, 40, 40), 2)
    for st in stations:
        dot((st["x"], st["y"]), (255, 255, 255), 2)
    bc.write_png(path, img)
    log("apercu", path)


# ---------------------------------------------------------------- sortie

def pack(pts, z, z0):
    return [[round(float(x), 2), round(float(y), 2), round(float(h) - z0, 2)] for (x, y), h in zip(pts[:, :2], z)]


def run_time(gap):
    """Temps de parcours d'un arret au suivant (meme modele que le jeu)."""
    v, a, b = VMAX, ACCEL, BRAKE
    if gap >= v * v / (2 * a) + v * v / (2 * b):
        return gap / v + v / (2 * a) + v / (2 * b)
    vp = math.sqrt(2.0 * gap * a * b / (a + b))
    return vp / a + vp / b


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", default="cache")
    ap.add_argument("--out", required=True)
    ap.add_argument("--preview")
    ap.add_argument("--survey", action="store_true")
    a = ap.parse_args()
    paths = fetch_transit(a.cache)
    tracks = Tracks(paths["rails"])
    by_name = load_stations(paths["transit"], tracks)
    if a.survey:
        survey(tracks, by_name)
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
    ground = Ground(a.cache, ter)
    plats, plat_tree = load_platforms(paths["transit"])
    half = bg.CITY_HALF
    lines_out, platforms = [], {}
    for spec in LINES:
        legs1, legs2, fold_t, fold_s = build_line(spec, tracks, by_name)
        pts1, tun1, bri1 = tracks.geometry(legs1)
        pts2, tun2, bri2 = tracks.geometry(legs2)
        stops1, len1 = stops_on(tracks, legs1, by_name)
        stops2, len2 = stops_on(tracks, legs2, by_name)
        pts = np.vstack([pts1, pts2[1:]])
        tun = np.concatenate([tun1, tun2[1:]])
        bri = np.concatenate([bri1, bri2[1:]])
        cum = cumulative(pts)
        total = float(cum[-1])
        names = [stop_spec(s)[0] for s in spec["stops"]]
        stops = stops1 + [(len1 + s, n, p) for s, n, p in stops2]
        turns = [(len1, names[-1], fold_t), (total, names[0], fold_s)]
        stops = turn_rules(stops, turns, total)
        z, _ = ground.track_z(pts, bri, tun)
        hidden = [[round(float(cum[k0]), 1), round(float(cum[k1]), 1)] for k0, k1 in runs_of(tun > 0.5)]
        inside = (np.abs(pts[:, 0]) < half) & (np.abs(pts[:, 1]) < half)
        cross = []
        for k0, k1 in runs_of(inside):
            if k1 > k0:
                cross += [cum[k0] + s for s in ground.crossings(pts[k0:k1 + 1], z[k0:k1 + 1])]
        # Quais : derriere la position d'arret (la tete de la rame s'arrete a la position), du cote du quai OSM.
        for s, name, p in stops:
            if not (abs(p[0]) < half - 60.0 and abs(p[1]) < half - 60.0):
                continue
            key = (p[2], round(p[3], 1))
            t = tangent_at(pts, cum, s)
            if key not in platforms:
                side = platform_side(plats, plat_tree, (p[0], p[1]), t)
                mid = s - TRAM_LENGTH_M / 2.0
                c = np.array([np.interp(mid, cum, pts[:, 0]), np.interp(mid, cum, pts[:, 1])])
                tm = tangent_at(pts, cum, mid, span=TRAM_LENGTH_M / 2.0)
                out = np.array([-tm[1], tm[0]]) * side
                centre = c + out * PLATFORM_OFFSET
                ends = np.array([centre - tm * TRAM_LENGTH_M / 2.0, centre, centre + tm * TRAM_LENGTH_M / 2.0])
                top = float(ground.surface(ends[:, 0], ends[:, 1]).max()) + PLATFORM_HEIGHT
                platforms[key] = {"name": name, "lines": set(), "x": round(float(centre[0]), 2),
                                  "y": round(float(centre[1]), 2), "z": round(top - ter.z0, 2),
                                  "dir": [round(float(tm[0]), 4), round(float(tm[1]), 4)],
                                  "out": [round(float(out[0]), 4), round(float(out[1]), 4)],
                                  "lengthM": TRAM_LENGTH_M + 2.0}
            platforms[key]["lines"].add(spec["ref"])
        # Temps d'un tour (meme modele que le jeu) : nombre de rames pour tenir l'intervalle.
        events = sorted([(s, DWELL_S, 0.0) for s, _, _ in stops] +
                        [(f, LAYOVER_S, TRAM_LENGTH_M) for f, _, fold in turns if fold])
        t_loop, u = 0.0, events[-1][0] + events[-1][2] - total if events else 0.0
        for s, dwell, jump in events:
            t_loop += run_time(max(s - u, 0.0)) + dwell
            u = s + jump
        log(f"{spec['ref']} : {total / 1000:.2f} km le tour, {len(stops)} arrets, {len(cross)} passages a niveau, "
            f"demi-tours {uturns(pts1)}/{uturns(pts2)}, tour en {t_loop / 60:.0f} min, "
            f"{max(1, round(t_loop / spec['headway']))} rames")
        log("    " + " > ".join(f"{n}" for s, n, _ in stops))
        lines_out.append({
            "ref": spec["ref"], "color": spec["color"], "headwayS": spec["headway"], "termini": list(spec["termini"]),
            "split": round(float(len1), 2), "lengthM": round(total, 2), "path": pack(pts, z, ter.z0),
            "hidden": hidden, "folds": [round(float(f), 2) for f, _, fold in turns if fold],
            "stops": [[round(float(s), 2), n] for s, n, _ in stops], "crossings": [round(float(s), 1) for s in cross]})
    # Voies a dessiner (rails) dans la ville, hors tunnels ; tabliers des ponts de tram sans chaussee.
    tracks_out, decks = [], []
    for l in tracks.links:
        z, covered = ground.track_z(l.q, l.bridge, l.tunnel)
        keep = (np.abs(l.q[:, 0]) < half) & (np.abs(l.q[:, 1]) < half) & (l.tunnel < 0.5)
        for k0, k1 in runs_of(keep):
            if k1 > k0:
                tracks_out.append(pack(l.q[k0:k1 + 1], z[k0:k1 + 1], ter.z0))
        for k0, k1 in runs_of(keep & (l.bridge > 0.5)):
            if k1 > k0 and covered[k0:k1 + 1].mean() < 0.5:
                decks.append(pack(l.q[k0:k1 + 1], z[k0:k1 + 1], ter.z0))
    stations = []
    for st in platforms.values():
        st["lines"] = "".join(sorted(st["lines"]))
        stations.append(st)
    stations.sort(key=lambda s: (s["name"], s["x"]))
    log(f"voies dessinees : {len(tracks_out)} morceaux ; quais : {len(stations)} ; ponts de tram sans chaussee : {len(decks)}")
    out = {
        "format": "NOSSEN Grenoble tram 1",
        "note": "metres est / nord depuis la place Victor-Hugo, hauteur au-dessus de l'origine de la carte ; "
                "lines[].path = la boucle d'une ligne (aller puis retour, split = debut du retour), sur l'axe de la voie ; "
                "stops = abscisses ou la tete de la rame s'arrete ; folds = retournements (la rame repart en sens "
                "inverse, sa queue devient sa tete) ; hidden = tunnels ; crossings = passages a niveau ; "
                "tracks = voies a dessiner ; stations = quais (centre, direction de la voie, cote du quai) ; "
                "decks = ponts de tram sans chaussee",
        "sources": "voies et arrets de tram (c) contributeurs OpenStreetMap (ODbL) via Overture Maps Foundation "
                   "(transportation et base, release 2026-12-16.0) ; relief Copernicus DEM GLO-30",
        "tramLengthM": TRAM_LENGTH_M, "dwellS": DWELL_S, "layoverS": LAYOVER_S,
        "vmaxMps": VMAX, "accelMps2": ACCEL, "brakeMps2": BRAKE,
        "lines": lines_out, "tracks": tracks_out, "stations": stations, "decks": decks,
    }
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out + ".part", "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, separators=(",", ":"))
    os.replace(a.out + ".part", a.out)
    log(f"ecrit {a.out} : {len(lines_out)} lignes ({os.path.getsize(a.out) // 1024} Ko)")
    if a.preview:
        preview(a.preview, ground, tracks, lines_out, stations)


def survey(tracks, by_name):
    """Extremites du graphe (terminus et voies de garage) avec l'arret le plus proche."""
    names = [(st.centre, name) for name, sts in by_name.items() for st in sts]
    log("extremites des voies :")
    for n, adj in enumerate(tracks.adj):
        if len(adj) == 1:
            x, y = tracks.xy[n]
            near = min(names, key=lambda c: np.linalg.norm(c[0] - tracks.xy[n]))
            log(f"   ({x:.0f}, {y:.0f}) a {np.linalg.norm(near[0] - tracks.xy[n]):.0f} m de {near[1]}")


if __name__ == "__main__":
    main()
