#!/usr/bin/env python3
"""Les lignes de bus de Grenoble pour NOSSEN.

Ecrit Content/NossenData/Grenoble/grenoble_bus.json, lu par le jeu (AMFBusNetwork) a cote de grenoble.mfgeo et
grenoble_tram.json.

Lignes, couleurs, traces, arrets et frequences : donnees GTFS du reseau M reso (Mobilites M - Metropole Grenobloise),
copie publique de la Mobility Database (MobilityData), service du mardi 2 juin 2026. Les lignes Chrono (C1 a C8),
Chrono peri (C10, C14) et Proximo (15 a 25) ; pas les Flexo (sur reservation), ni les navettes et lignes Nature.

Chaque bus roule sur les rues de la carte du jeu : le trace GTFS est recale sur les routes de build_grenoble.py (memes
morceaux, meme hauteur de chaussee, ponts compris), puis decale a droite de l'axe. Les lignes sans trace dans le GTFS
suivent le plus court chemin d'un arret au suivant. Une ligne est une boucle : l'aller, le demi-tour au terminus, le
retour, le demi-tour a l'autre bout.

Usage :
  python build_grenoble_bus.py --cache cache --out ../../Content/NossenData/Grenoble/grenoble_bus.json [--preview bus.png]
  python build_grenoble_bus.py --cache cache --survey      (les traces GTFS sont-ils sur les rues de la carte ?)
"""
import argparse, collections, csv, datetime, io, json, math, os, sys, urllib.request, zipfile

import numpy as np
import pyarrow.parquet as pq
import shapely
from shapely.geometry import box, Point

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_grenoble as bg

# ---------------------------------------------------------------- reglages

GTFS_URL = ("https://storage.googleapis.com/mdb-latest/"
            "fr-auvergne-rhone-alpes-transports-de-lagglomeration-grenobloise-tag-gtfs-1055.zip")
GTFS_FILE = "gtfs_mreso.zip"
SERVICE_DAY = datetime.date(2026, 6, 2)     # un mardi en periode scolaire
EVENING = (16 * 3600, 20 * 3600)            # l'intervalle d'une ligne : ses departs entre 16 h et 20 h (le jeu est au crepuscule)
NETWORKS = ("CHRONO", "CHRONO_PERI", "PROXIMO")
ARTICULATED = ("CHRONO",)                   # les Chrono en bus articules de 18 m, les autres en 12 m
MIN_IN_CITY_M = 500.0                       # une ligne qui passe a peine dans la ville du jeu n'y roule pas

STEP = 3.0              # un point tous les 3 m le long des lignes
ANCHOR_M = 30.0         # recalage : un point du trace GTFS tous les 30 m est cale sur une rue de la carte...
SNAP_M = 14.0           # ... a moins de 14 m de son axe, dans le meme sens (a 35 degres pres)
ALIGN_COS = math.cos(math.radians(35.0))
STOP_SNAP_M = 45.0      # un arret plus loin que ca du trajet de sa ligne n'est pas desservi
LANE_M = 1.7            # le bus roule a droite de l'axe de la rue...
BUS_HALF_WIDTH = 1.28   # ... sans deborder de la chaussee
POLE_MIN, POLE_MAX = 1.9, 10.0      # du trajet du bus au poteau d'arret, a droite
DOOR_M = 1.5            # la tete du bus s'arrete un peu apres le poteau : la porte avant devant lui
PULL_MAX = 3.0          # a l'arret, le bus se rabat vers le trottoir de 3 m au plus...
PULL_GAP = 0.35         # ... jusqu'a cette distance de la bordure, la ou la chaussee est la plus etroite sous lui
DWELL_S = 15.0
LAYOVER_S = 240.0       # attente au terminus
VMAX, ACCEL, BRAKE = 12.5, 1.0, 1.3       # 45 km/h en ville
BUS_LENGTH = {False: 12.0, True: 18.0}
HIDE_OFFROAD_M = 45.0   # dans la ville, un bout de trajet hors des rues de la carte plus long que ca : tunnel, bus cache
SHELTER_SIZE = (4.2, 1.6)
SHELTER_BACK = 3.0      # le milieu de l'abri, avant le poteau le long du trottoir (le jeu le pose la)
CITY_MARGIN = 40.0      # les bus ne sont pas dessines au bord de la ville du jeu ni au-dela


def log(*a):
    print(*a, flush=True)


# ---------------------------------------------------------------- GTFS

def fetch_gtfs(cache):
    path = os.path.join(cache, GTFS_FILE)
    if not os.path.exists(path):
        os.makedirs(cache, exist_ok=True)
        log("telechargement du GTFS M reso (Mobility Database)")
        urllib.request.urlretrieve(GTFS_URL, path + ".part")
        os.replace(path + ".part", path)
    return path


def seconds(hms):
    h, m, s = (int(v) for v in hms.split(":"))
    return h * 3600 + m * 60 + s


def project(lonlat):
    e, n = bg.L93.transform(lonlat[:, 0], lonlat[:, 1])
    return np.c_[np.asarray(e) - bg.E0, np.asarray(n) - bg.N0]


class Gtfs:
    """Ce qui roule le jour de service : par ligne et par sens, les tournees (trace, suite d'arrets) et leur nombre."""

    def __init__(self, path, day):
        z = zipfile.ZipFile(path)
        rows = lambda name: csv.DictReader(io.TextIOWrapper(z.open(name), "utf-8-sig"))
        self.routes = {r["route_id"]: r for r in rows("routes.txt")}
        self.stops = {r["stop_id"]: r for r in rows("stops.txt")}
        wd = ("monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday")[day.weekday()]
        ds = day.strftime("%Y%m%d")
        on = {c["service_id"] for c in rows("calendar.txt") if c[wd] == "1" and c["start_date"] <= ds <= c["end_date"]}
        for e in rows("calendar_dates.txt"):
            if e["date"] == ds:
                (on.add if e["exception_type"] == "1" else on.discard)(e["service_id"])
        wanted = {rid for rid, r in self.routes.items() if r["route_type"] == "3" and r["network_id"] in NETWORKS}
        self.trips = {t["trip_id"]: t for t in rows("trips.txt") if t["service_id"] in on and t["route_id"] in wanted}
        seq = collections.defaultdict(list)
        for r in rows("stop_times.txt"):
            if r["trip_id"] in self.trips:
                seq[r["trip_id"]].append((int(r["stop_sequence"]), r["stop_id"], seconds(r["departure_time"] or r["arrival_time"])))
        self.patterns = collections.defaultdict(collections.Counter)     # (ligne, sens) -> {(trace, arrets): tournees}
        self.evening = collections.Counter()                              # (ligne, sens) -> departs entre 16 h et 20 h
        self.headsign = {}                                                # (trace, arrets) -> girouette
        for tid, st in seq.items():
            st.sort()
            t = self.trips[tid]
            key = (t["route_id"], t["direction_id"])
            pattern = (t["shape_id"], tuple(s for _, s, _ in st))
            self.patterns[key][pattern] += 1
            self.headsign.setdefault(pattern, t["trip_headsign"])
            if EVENING[0] <= st[0][2] < EVENING[1]:
                self.evening[key] += 1
        shapes = collections.defaultdict(list)
        for r in rows("shapes.txt"):
            shapes[r["shape_id"]].append((int(r["shape_pt_sequence"]), float(r["shape_pt_lon"]), float(r["shape_pt_lat"])))
        self.shapes = {}
        for sid, p in shapes.items():
            p.sort()
            self.shapes[sid] = project(np.array([[lon, lat] for _, lon, lat in p]))
        log(f"GTFS : {len(self.trips)} tournees de bus le {day.isoformat()} sur {len(wanted)} lignes")

    def stop_xy(self, sid):
        s = self.stops[sid]
        return project(np.array([[float(s["stop_lon"]), float(s["stop_lat"])]]))[0]

    def headway(self, rid):
        """Secondes entre deux bus le soir : la moyenne des deux sens."""
        n = [self.evening[(rid, d)] for d in ("0", "1") if self.evening[(rid, d)]]
        return (EVENING[1] - EVENING[0]) / (sum(n) / len(n)) if n else 0.0


def stop_label(name):
    """"Grenoble, Victor Hugo" -> "Victor Hugo" : le panneau ne donne pas la commune."""
    return name.split(", ", 1)[1].strip() if ", " in name else name.strip()


def line_rank(route):
    """Chrono, Chrono peri, Proximo ; puis par numero."""
    ref = route["route_short_name"]
    num = int("".join(c for c in ref if c.isdigit()) or 0)
    return (NETWORKS.index(route["network_id"]), num, ref)


# ---------------------------------------------------------------- geometrie

def unit(v):
    n = np.linalg.norm(v)
    return v / n if n > 1e-9 else np.array([1.0, 0.0])


def cumulative(pts):
    return np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(pts[:, :2], axis=0), axis=1))])


def cumulative3(pts):
    """Abscisses en 3D, comme le jeu mesure un trajet (en cote, ca compte : quelques centaines de metres par ligne)."""
    return np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(pts[:, :3], axis=0), axis=1))])


def resample(pts, step):
    """Un point tous les `step` metres au plus (les sommets gardes), toutes les colonnes interpolees."""
    out = [pts[0]]
    for a, b in zip(pts[:-1], pts[1:]):
        n = max(1, int(math.ceil(np.linalg.norm(b[:2] - a[:2]) / step)))
        for k in range(1, n + 1):
            out.append(a + (b - a) * (k / n))
    return np.array(out)


def dedupe(pts, *cols, gap=0.05):
    keep = np.r_[True, np.linalg.norm(np.diff(pts[:, :2], axis=0), axis=1) > gap]
    return (pts[keep],) + tuple(c[keep] for c in cols)


def tangents(pts, span=2, closed=False):
    """Direction (unitaire, a plat) en chaque point, sur +-span points."""
    n = len(pts)
    if closed:
        d = np.roll(pts[:, :2], -span, axis=0) - np.roll(pts[:, :2], span, axis=0)
    else:
        i = np.arange(n)
        d = pts[np.minimum(i + span, n - 1), :2] - pts[np.maximum(i - span, 0), :2]
    nrm = np.linalg.norm(d, axis=1, keepdims=True)
    return np.where(nrm > 1e-9, d / np.maximum(nrm, 1e-9), np.array([[1.0, 0.0]]))


def smooth_closed(v, passes, span):
    for _ in range(passes):
        v = sum(np.roll(v, k, axis=0) for k in range(-span, span + 1)) / (2 * span + 1)
    return v


def inside_city(pts, margin=0.0):
    h = bg.CITY_HALF - margin
    return (np.abs(pts[:, 0]) < h) & (np.abs(pts[:, 1]) < h)


def runs_of(mask):
    out, start = [], None
    for k, v in enumerate(mask):
        if v and start is None:
            start = k
        if (not v or k == len(mask) - 1) and start is not None:
            out.append((start, k if v else k - 1))
            start = None
    return out


def simplify(pts, tol):
    """Douglas-Peucker en 3D (la hauteur comptee double), tolerance par point ; extremites gardees."""
    n = len(pts)
    keep = np.zeros(n, bool)
    keep[0] = keep[-1] = True
    q = pts * np.array([1.0, 1.0, 2.0])
    stack = [(0, n - 1)]
    while stack:
        a, b = stack.pop()
        if b <= a + 1:
            continue
        ab = q[b] - q[a]
        L = np.linalg.norm(ab)
        rel = q[a + 1:b] - q[a]
        if L < 1e-9:
            d = np.linalg.norm(rel, axis=1)
        else:
            d = np.linalg.norm(np.cross(rel, ab / L), axis=1)
        k = int(np.argmax(d / tol[a + 1:b]))
        if d[k] > tol[a + 1 + k]:
            keep[a + 1 + k] = True
            stack += [(a, a + 1 + k), (a + 1 + k, b)]
    return np.nonzero(keep)[0]


# ---------------------------------------------------------------- recalage sur les rues de la carte

class Matcher:
    """Les rues de la carte (le graphe de build_grenoble_courses : memes morceaux et memes hauteurs que le maillage)."""

    def __init__(self, net, ter):
        self.net, self.ter = net, ter
        self.class_cost = net.cost

    def direction(self, link, s):
        k = int(np.clip(np.searchsorted(link.cum, s, side="right") - 1, 0, len(link.q) - 2))
        return unit(link.q[k + 1] - link.q[k])

    def snap(self, p, t=None, radius=SNAP_M, strict=True):
        """(morceau, abscisse, sens) de l'axe de rue le plus proche de p, a moins de radius, aligne sur t si donne (a
        35 degres pres, sauf si strict est faux) ; le sens est +1 si l'on roule du debut a la fin du morceau."""
        poi = Point(float(p[0]), float(p[1]))
        best = None
        for i in self.net.tree.query(poi.buffer(radius)):
            link = self.net.links[i]
            s = link.line.project(poi)
            d = link.line.interpolate(s).distance(poi)
            if d > radius:
                continue
            dot = float(np.dot(self.direction(link, s), t)) if t is not None else 1.0
            if t is not None and strict and abs(dot) < ALIGN_COS:
                continue
            if best is None or d < best[0]:
                best = (d, int(i), float(s), 1 if dot >= 0.0 else -1)
        return None if best is None else best[1:]

    def leg(self, a, b, uniform):
        """Plus court chemin d'un point cale a un autre : points (x, y, hauteur de chaussee), ou None. uniform : chaque
        metre se vaut (recalage) ; sinon les grands axes sont preferes (d'un arret au suivant)."""
        self.net.cost = (lambda link, preferred: 1.0) if uniform else self.class_cost
        try:
            pts, _, _, _ = self.net.leg((a[0], a[1]), (b[0], b[1]), set(), a[2])
        except RuntimeError:
            return None
        finally:
            self.net.cost = self.class_cost
        return pts if len(pts) >= 2 else None

    def match(self, dense):
        """Un trace GTFS (tous les STEP m) recale : points (x, y, z) et, pour chacun, s'il suit une rue de la carte (z de la
        chaussee) ou non (z a remplir). Entre deux points cales, le plus court chemin dans les rues ; s'il fait un detour,
        le trace GTFS tel quel."""
        n = len(dense)
        cum = cumulative(dense)
        tang = tangents(dense)
        city = inside_city(dense, margin=20.0)
        idx = sorted({int(k) for k in np.searchsorted(cum, np.arange(0.0, cum[-1], ANCHOR_M))} | {n - 1})
        pieces, last, start = [], None, 0
        for k in idx:
            snap = self.snap(dense[k], tang[k]) if city[k] else None
            if snap is None:
                continue
            if last is not None:
                ka, sa = last
                pts = self.leg(sa, snap, uniform=True)
                if pts is not None and cumulative(pts)[-1] <= 1.3 * (cum[k] - cum[ka]) + 15.0:
                    if ka > start:
                        pieces.append((raw(dense[start:ka + 1]), False))
                    pieces.append((pts, True))
                    start = k
            last = (k, snap)
        if start < n - 1:
            pieces.append((raw(dense[start:]), False))
        return assemble(pieces)

    def route_stops(self, stops_xy):
        """Une tournee sans trace : d'arret en arret par le plus court chemin dans les rues (grands axes preferes)."""
        pieces = []
        for a, b in zip(stops_xy[:-1], stops_xy[1:]):
            t = unit(b - a)
            # La rue de l'arret dans le sens d'un arret a l'autre, sinon (rue en biais, carrefour) la plus proche.
            sa = (self.snap(a, t, 40.0) or self.snap(a, t, 40.0, strict=False)) if inside_city(a[None], 20.0)[0] else None
            sb = (self.snap(b, t, 40.0) or self.snap(b, t, 40.0, strict=False)) if inside_city(b[None], 20.0)[0] else None
            pts = self.leg(sa, sb, uniform=False) if sa and sb else None
            if pts is not None and cumulative(pts)[-1] <= 4.0 * np.linalg.norm(b - a) + 200.0:
                pieces.append((pts, True))
            else:
                if inside_city(np.array([a, b]), 20.0).any():
                    log(f"     d'arret en arret en ligne droite : {np.linalg.norm(b - a):.0f} m, de ({a[0]:.0f}, "
                        f"{a[1]:.0f}) a ({b[0]:.0f}, {b[1]:.0f})")
                pieces.append((raw(np.array([a, b])), False))
        return assemble(pieces)

    def connect(self, a, ta, b, tb):
        """Le demi-tour d'un terminus : du bout d'une tournee au debut de la suivante."""
        if np.linalg.norm(b[:2] - a[:2]) < 2.0:
            return None
        sa = self.snap(a, ta, radius=25.0) if inside_city(a[None, :2], 20.0)[0] else None
        sb = self.snap(b, tb, radius=25.0) if inside_city(b[None, :2], 20.0)[0] else None
        pts = self.leg(sa, sb, uniform=False) if sa and sb else None
        if pts is not None and cumulative(pts)[-1] <= 4.0 * np.linalg.norm(b[:2] - a[:2]) + 400.0:
            return assemble([(pts, True)])
        # Pas de rue pour le demi-tour : en ligne droite (un point tous les STEP m, que la boucle cachera).
        return assemble([(raw(resample(np.array([a[:2], b[:2]]), STEP)), False)])

    def road_z(self, p, near):
        """Hauteur de la chaussee de la carte sous p, la plus proche de near ; None hors chaussee."""
        poi = Point(float(p[0]), float(p[1]))
        best = None
        for i in self.net.tree.query(poi.buffer(12.0)):
            link = self.net.links[i]
            s = link.line.project(poi)
            if link.line.interpolate(s).distance(poi) > link.w / 2.0:
                continue
            h = float(np.interp(s, link.cum, link.h))
            if best is None or abs(h - near) < abs(best - near):
                best = h
        return best

    def fill_heights(self, pts, onmap):
        """Les points hors du recalage : la chaussee sous eux (la plus proche de la hauteur precedente), sinon le relief.
        Renvoie aussi, pour chaque point, s'il est sur une chaussee de la carte."""
        z = pts[:, 2].copy()
        onroad = onmap.copy()
        prev = None
        for k in range(len(z)):
            if onmap[k]:
                prev = z[k]
                continue
            terr = float(self.ter.height(pts[k:k + 1, 0], pts[k:k + 1, 1])[0])
            near = prev if prev is not None else terr
            h = self.road_z(pts[k], near) if inside_city(pts[k:k + 1, :2])[0] else None
            if h is not None and abs(h - near) < 3.0:
                z[k], onroad[k] = h, True
            else:
                z[k] = terr + 0.15
            prev = z[k]
        return z, onroad

    def widths(self, pts):
        pairs, near = self.net.tree.query_nearest(shapely.points(pts[:, 0], pts[:, 1]), return_distance=True,
                                                  all_matches=False)
        w = np.full(len(pts), 7.0)
        w[pairs[0]] = [self.net.links[i].w if d < 6.0 else 7.0 for i, d in zip(pairs[1], near)]
        return w


def raw(xy):
    return np.c_[xy[:, :2], np.full(len(xy), np.nan)]


def assemble(pieces):
    pts = np.vstack([p for p, _ in pieces])
    onmap = np.concatenate([np.full(len(p), bool(m)) for p, m in pieces])
    return dedupe(pts, onmap)


def remove_spurs(pts, flags):
    import build_grenoble_courses as bc
    p, f = bc.remove_spurs(pts, list(flags), False)
    return p, np.array(f, bool)


# ---------------------------------------------------------------- une ligne

def choose_patterns(gtfs, rid):
    """L'aller : la tournee la plus courante d'un sens ; le retour : parmi les courantes de l'autre sens, celle qui part
    d'ou l'aller arrive et revient a son depart."""
    out = {d: gtfs.patterns[(rid, d)] for d in ("0", "1") if gtfs.patterns.get((rid, d))}
    if not out:
        return []
    first = "0" if "0" in out else "1"
    p0 = out[first].most_common(1)[0][0]
    if len(out) < 2:
        return [p0]
    other = "1" if first == "0" else "0"
    top = out[other].most_common(1)[0][1]
    a, b = gtfs.stop_xy(p0[1][0]), gtfs.stop_xy(p0[1][-1])
    best = None
    for p, n in out[other].items():
        if n < 0.3 * top:
            continue
        gap = np.linalg.norm(gtfs.stop_xy(p[1][0]) - b) + np.linalg.norm(gtfs.stop_xy(p[1][-1]) - a)
        score = gap - 5.0 * n
        if best is None or score < best[0]:
            best = (score, p)
    return [p0, best[1]]


def run_time(gap):
    """D'un arret au suivant (meme modele que le jeu)."""
    v, a, b = VMAX, ACCEL, BRAKE
    if gap >= v * v / (2 * a) + v * v / (2 * b):
        return gap / v + v / (2 * a) + v / (2 * b)
    vp = math.sqrt(2.0 * gap * a * b / (a + b))
    return vp / a + vp / b


def build_line(route, pats, gtfs, matcher, ter, buildings, markers):
    ref = route["route_short_name"]
    trips = []
    for shape_id, stop_ids in pats:
        sxy = np.array([gtfs.stop_xy(s) for s in stop_ids])
        if shape_id and shape_id in gtfs.shapes:
            dense = resample(gtfs.shapes[shape_id], STEP)
            # Le trace du premier au dernier arret : certains continuent au-dela (trace partage avec une tournee plus
            # longue, retour au depot).
            ks, ds = place_stops(dense[:, :2], sxy)
            if ds[0] < STOP_SNAP_M and ds[-1] < STOP_SNAP_M and ks[-1] - ks[0] >= 2:
                dense = dense[ks[0]:ks[-1] + 1]
            pts, onmap = matcher.match(dense)
            how = "trace"
        else:
            pts, onmap = matcher.route_stops(sxy)
            how = "arrets"
        pts, onmap = remove_spurs(pts, onmap)
        trips.append({"pts": pts, "onmap": onmap, "stops": stop_ids, "how": how,
                      "headsign": stop_label(gtfs.headsign.get((shape_id, stop_ids), "") or
                                             gtfs.stops[stop_ids[-1]]["stop_name"])})
    # La boucle : chaque tournee, puis le demi-tour vers le debut de la suivante.
    parts, starts = [], []
    total = 0
    for i, t in enumerate(trips):
        starts.append(total)
        parts.append((t["pts"], t["onmap"], np.zeros(len(t["pts"]), bool)))
        total += len(t["pts"])
        nxt = trips[(i + 1) % len(trips)]
        ta = tangents(t["pts"])[-1]
        tb = tangents(nxt["pts"])[0]
        c = matcher.connect(t["pts"][-1], ta, nxt["pts"][0], tb)
        if c is not None:
            straight = not c[1].any()       # pas de rue pour ce demi-tour : le bus y est cache
            if straight and inside_city(c[0][:, :2], CITY_MARGIN).any():
                log(f"     {ref} demi-tour {i} sans rue, cache : {np.linalg.norm(c[0][-1, :2] - c[0][0, :2]):.0f} m, "
                    f"de ({c[0][0, 0]:.0f}, {c[0][0, 1]:.0f}) a ({c[0][-1, 0]:.0f}, {c[0][-1, 1]:.0f})")
            parts.append((c[0][1:-1], c[1][1:-1], np.full(len(c[0]) - 2, straight)))
            total += len(c[0]) - 2
    pts = np.vstack([p for p, _, _ in parts])
    onmap = np.concatenate([m for _, m, _ in parts])
    nowhere = np.concatenate([s for _, _, s in parts])
    z, onroad = matcher.fill_heights(pts, onmap)
    pts = np.c_[pts[:, :2], z]
    marks = np.zeros(len(pts))
    for i, s in enumerate(starts):
        marks[s] = i + 1            # debut de chaque tournee
    cols = np.c_[pts, onmap.astype(float), onroad.astype(float), marks, nowhere.astype(float)]
    keep = np.r_[True, np.linalg.norm(np.diff(cols[:, :2], axis=0), axis=1) > 0.05]
    for k in np.nonzero(~keep)[0]:
        if cols[k, 5] > 0:          # le debut d'une tournee confondu avec le point d'avant : la marque y passe
            j = k - 1
            while not keep[j]:
                j -= 1
            cols[j, 5] = cols[k, 5]
    cols = cols[keep]
    # Boucle fermee : un point tous les 3 m, virages arrondis, puis a droite de l'axe.
    closed = np.vstack([cols, cols[:1]])
    dense = resample(closed, STEP)[:-1]
    first_of = [int(np.nonzero(dense[:, 5] == i + 1)[0][0]) for i in range(len(trips))]
    xy = smooth_closed(dense[:, :2], passes=2, span=2)
    zz = smooth_closed(dense[:, 2], passes=1, span=1)
    t = tangents(xy, closed=True)
    right = np.c_[t[:, 1], -t[:, 0]]
    w = matcher.widths(xy)
    lane = np.minimum(LANE_M, np.maximum(0.0, w / 2.0 - (BUS_HALF_WIDTH + 0.07)))
    path = np.c_[xy + right * lane[:, None], zz]
    onroad = dense[:, 4] > 0.5
    onmap = dense[:, 3] > 0.5
    # Simplification (moins fine hors de la ville), puis abscisses sur la boucle simplifiee.
    city = inside_city(path, CITY_MARGIN)
    keep = simplify(np.vstack([path, path[:1]]), np.r_[np.where(city, 0.12, 1.5), 0.12])
    keep = keep[keep < len(path)]
    cum_dense = cumulative(np.vstack([path, path[:1]]))
    # Les points tels qu'ecrits (arrondis, hauteur depuis l'origine de la carte) : leurs abscisses sont celles du jeu.
    out_pts = path[keep]
    out_pts = np.c_[np.round(out_pts[:, 0], 2), np.round(out_pts[:, 1], 2), np.round(out_pts[:, 2] - ter.z0, 2)]
    cum_out = cumulative3(np.vstack([out_pts, out_pts[:1]]))
    length = float(cum_out[-1])
    to_out = lambda s: float(np.interp(s, np.r_[cum_dense[keep], cum_dense[-1]], cum_out))
    # Bus caches : hors de la ville, et dans les tunnels (un long bout hors des rues de la carte).
    hide = ~city | (dense[:, 6] > 0.01)
    for k0, k1 in runs_of(city & ~onroad):
        if cum_dense[k1 + 1] - cum_dense[k0] > HIDE_OFFROAD_M:
            hide[k0:k1 + 1] = True
    hidden = [[round(to_out(cum_dense[k0]), 1), round(to_out(cum_dense[k1 + 1]), 1)] for k0, k1 in runs_of(hide)]
    # Arrets : projetes sur le trajet de leur tournee, dans l'ordre.
    halts, served, missed = [], 0, 0
    for ti, trip in enumerate(trips):
        lo = first_of[ti]
        hi = first_of[ti + 1] if ti + 1 < len(trips) else len(path)
        sxy = np.array([gtfs.stop_xy(sid) for sid in trip["stops"]])
        ks, ds = place_stops(path[lo:hi, :2], sxy)
        for j, sid in enumerate(trip["stops"]):
            p = sxy[j]
            k = lo + int(ks[j])
            if ds[j] > STOP_SNAP_M and city[k]:
                missed += 1
                if os.environ.get("NOSSEN_BUS_DEBUG") == ref:
                    log(f"     {ref} sens {ti} : {stop_label(gtfs.stops[sid]['stop_name'])} a {ds[j]:.0f} m du trajet")
                continue
            # (Hors de la ville, sur un trace grossier, l'arret compte quand meme pour l'horaire.)
            last_stop = j == len(trip["stops"]) - 1
            first_stop = j == 0
            # Au terminus : on descend a l'arrivee, on attend au depart (le meme arret s'ils se touchent).
            wait = LAYOVER_S if first_stop else DWELL_S
            name = stop_label(gtfs.stops[sid]["stop_name"])
            # Rabattu vers le trottoir sur toute sa longueur a l'arret (et un peu avant) : la place jusqu'a la bordure.
            near = np.arange(k - 8, k + 3) % len(path)
            room = float(np.min(w[near] / 2.0 - lane[near])) - BUS_HALF_WIDTH - PULL_GAP
            pull = round(min(PULL_MAX, max(0.0, room)), 2) if city[k] and onroad[k] else 0.0
            halts.append([to_out(cum_dense[k]) + DOOR_M, wait, name, last_stop, pull])
            served += 1
            if city[k]:
                add_marker(markers, sid, name, p, path, k, t[k], right[k], w[k], lane[k], matcher, ter, buildings, ref,
                           route["network_id"])
    halts = merge_halts(halts, length)
    split = to_out(cum_dense[first_of[1]]) if len(trips) > 1 else length
    # Temps d'un tour (meme modele que le jeu) et nombre de bus pour tenir l'intervalle du soir.
    t_loop, u = 0.0, halts[-1][0] - length if halts else 0.0
    for s, wait, *_ in halts:
        t_loop += run_time(max(s - u, 0.0)) + wait
        u = s
    headway = gtfs.headway(route["route_id"])
    buses = max(1, round(t_loop / headway)) if headway > 0 else 1
    in_city = float(np.sum(np.diff(cum_dense)[:len(path)][city]))
    log(f"{ref:4s} {length / 1000:5.1f} km le tour ({in_city / 1000:4.1f} dans la ville, sur les rues de la carte "
        f"{onmap[city].mean() * 100 if city.any() else 0:3.0f} %), {served} arrets ({missed} hors trajet), "
        f"{'/'.join(t['how'] for t in trips)}, un bus toutes les {headway / 60:4.1f} min, tour en {t_loop / 60:3.0f} min, "
        f"{buses} bus ; caches {sum(b - a for a, b in hidden) / 1000:4.1f} km")
    return {
        "ref": ref, "network": route["network_id"], "color": route["route_color"].upper(),
        "textColor": (route["route_text_color"] or "FFFFFF").upper(),
        "termini": [trips[-1]["headsign"] if len(trips) > 1 else trips[0]["headsign"], trips[0]["headsign"]],
        "headwayS": round(headway, 1), "buses": buses, "articulated": route["network_id"] in ARTICULATED,
        "busLengthM": BUS_LENGTH[route["network_id"] in ARTICULATED],
        "lengthM": round(length, 2), "split": round(split, 2),
        "path": [[float(x), float(y), float(h)] for x, y, h in out_pts],
        "hidden": hidden, "halts": [[round(s, 2), w_, n, p] for s, w_, n, p in halts],
    }, in_city


def place_stops(path_xy, stops_xy, cap=150.0, early=0.002):
    """Les arrets d'une tournee sur son trajet, tous a la fois et dans l'ordre (programmation dynamique) : la suite
    d'indices croissante qui les met au plus pres. Un arret loin du trajet (plafonne a `cap`) ne decale pas les autres ;
    `early` (m par point) prefere le premier passage quand la ligne repasse dans la meme rue."""
    m = len(path_xy)
    idx = np.arange(m)
    dist = [np.linalg.norm(path_xy - p, axis=1) for p in stops_xy]
    back = []
    cost = None
    for d in dist:
        here = np.minimum(d, cap) + early * idx
        if cost is None:
            cost = here
            back.append(idx)
            continue
        run = np.minimum.accumulate(cost)
        arg = np.maximum.accumulate(np.where(cost <= run, idx, 0))      # le meilleur indice precedent, <= k
        back.append(arg)
        cost = run + here
    k = int(np.argmin(cost))
    ks = [k]
    for j in range(len(stops_xy) - 1, 0, -1):
        k = int(back[j][k])
        ks.append(k)
    ks.reverse()
    return np.array(ks), np.array([dist[j][k] for j, k in enumerate(ks)])


def merge_halts(halts, length):
    """Dans l'ordre le long de la boucle ; deux arrets a moins de 8 m l'un de l'autre (terminus en boucle) n'en font
    qu'un, avec la plus longue attente (et le plus grand rabattement)."""
    halts = sorted([[s % length, w, n, p] for s, w, n, _, p in halts])
    out = []
    for h in halts:
        if out and h[0] - out[-1][0] < 8.0:
            out[-1][1] = max(out[-1][1], h[1])
            out[-1][3] = max(out[-1][3], h[3])
            continue
        out.append(h)
    if len(out) > 1 and out[0][0] + length - out[-1][0] < 8.0:
        out[0][1] = max(out[0][1], out[-1][1])
        out[0][3] = max(out[0][3], out[-1][3])
        out.pop()
    return out


# ---------------------------------------------------------------- poteaux d'arret

def add_marker(markers, sid, name, p, path, k, t, right, w, lane, matcher, ter, buildings, ref, network):
    """Le poteau d'un arret, a droite du bus : la ou le GTFS le met s'il est sur le trottoir, sinon au bord de la
    chaussee ; un abri pour les arrets Chrono et ceux de plusieurs lignes, s'il y a la place."""
    if sid not in markers:
        c = path[k, :2]
        side = float(np.dot(p - c, right))
        along = float(np.dot(p - c, t))
        if POLE_MIN <= side <= POLE_MAX and abs(along) < 6.0:
            at = p
        else:
            at = c + right * max(POLE_MIN + 0.3, w / 2.0 - lane + 0.7)
            side = float(np.dot(at - c, right))
        ground = matcher.road_z(at, path[k, 2])
        terr = float(ter.height(np.array([at[0]]), np.array([at[1]]))[0])
        z = ground if ground is not None and abs(ground - path[k, 2]) < 1.0 else max(terr, path[k, 2] - 0.3)
        markers[sid] = {"name": name, "x": float(at[0]), "y": float(at[1]), "z": z, "dir": t.copy(), "out": right.copy(),
                        "lines": [], "networks": set(), "side": side}
    m = markers[sid]
    if ref not in m["lines"]:
        m["lines"].append(ref)
        m["networks"].add(network)


def finish_markers(markers, buildings, tree, order, z0):
    out, seen = [], []
    for sid, m in markers.items():
        at = np.array([m["x"], m["y"]])
        if any(np.linalg.norm(at - q) < 3.0 for q in seen):
            continue
        seen.append(at)
        shelter = "CHRONO" in m["networks"] or len(m["lines"]) >= 2
        if shelter and tree is not None:
            t, o = m["dir"], m["out"]
            c = at - t * SHELTER_BACK + o * (0.25 + SHELTER_SIZE[1] / 2.0)
            hx, hy = t * SHELTER_SIZE[0] / 2.0, o * SHELTER_SIZE[1] / 2.0
            foot = shapely.Polygon([c - hx - hy, c + hx - hy, c + hx + hy, c - hx + hy])
            if any(buildings[i].intersects(foot) for i in tree.query(foot)):
                shelter = False
        out.append({"name": m["name"], "x": round(m["x"], 2), "y": round(m["y"], 2), "z": round(m["z"] - z0, 2),
                    "dir": [round(float(m["dir"][0]), 4), round(float(m["dir"][1]), 4)],
                    "out": [round(float(m["out"][0]), 4), round(float(m["out"][1]), 4)],
                    "lines": sorted(m["lines"], key=order), "shelter": shelter})
    out.sort(key=lambda s: (s["name"], s["x"]))
    return out


def load_buildings(cache):
    t = pq.read_table(os.path.join(cache, "buildings.parquet"), columns=["geometry"])
    rect = box(-bg.CITY_HALF, -bg.CITY_HALF, bg.CITY_HALF, bg.CITY_HALF)
    out = []
    for g in shapely.from_wkb(t.column("geometry").to_pylist()):
        if g is None:
            continue
        g = bg.project_geom(g)
        if g.intersects(rect) and g.area > 8.0:
            out.append(g.buffer(0.2))
    return out, shapely.STRtree(out) if out else None


# ---------------------------------------------------------------- controles

def survey(gtfs, net):
    """Les traces GTFS sont-ils sur les rues de la carte ? Distance de chaque point (tous les 3 m, dans la ville) a
    l'axe de route le plus proche."""
    for rid, r in sorted(gtfs.routes.items(), key=lambda kv: kv[1]["route_short_name"]):
        for sid, stops in choose_patterns(gtfs, rid):
            if not sid or sid not in gtfs.shapes:
                log(f"{r['route_short_name']:4s} sans trace ({len(stops)} arrets)")
                continue
            q = gtfs.shapes[sid]
            gaps = np.linalg.norm(np.diff(q, axis=0), axis=1)
            dense = resample(q, STEP)
            dense = dense[inside_city(dense)]
            if len(dense) == 0:
                log(f"{r['route_short_name']:4s} {sid}: hors de la ville")
                continue
            pairs, near = net.tree.query_nearest(shapely.points(dense[:, 0], dense[:, 1]), return_distance=True,
                                                 all_matches=False)
            idx = np.zeros(len(dense), int)
            dist = np.zeros(len(dense))
            idx[pairs[0]], dist[pairs[0]] = pairs[1], near
            w = np.array([net.links[i].w for i in idx])
            log(f"{r['route_short_name']:4s} {sid:12s} {len(q):4d} sommets (ecart moyen {gaps.mean():5.1f} m, max "
                f"{gaps.max():5.0f} m) ; dans la ville {len(dense) * STEP / 1000:4.1f} km : axe a {np.median(dist):4.1f} m "
                f"en mediane, 95 % a {np.percentile(dist, 95):5.1f} m, hors chaussee {(dist > w / 2.0).mean() * 100:4.1f} %")


def preview(path, net, lines_out, stops, z0, size=1800):
    """Apercu : rues en gris, lignes dans leur couleur (plus sombres la ou les bus sont caches), arrets en blanc."""
    import build_grenoble_courses as bc
    half = bg.CITY_HALF
    scale = (size - 1) / (2 * half)
    img = np.full((size, size, 3), 16, np.uint8)

    def px(xy):
        return np.c_[(xy[:, 0] + half) * scale, (half - xy[:, 1]) * scale]

    def line(xy, color, thick):
        p = px(xy)
        for a, b in zip(p[:-1], p[1:]):
            n = int(max(abs(b - a))) + 2
            q = np.rint(a + (b - a) * np.linspace(0.0, 1.0, n)[:, None]).astype(int)
            for dx in range(thick):
                for dy in range(thick):
                    x, y = q[:, 0] + dx, q[:, 1] + dy
                    ok = (x >= 0) & (x < size) & (y >= 0) & (y < size)
                    img[y[ok], x[ok]] = color

    for link in net.links:
        major = link.cls in ("motorway", "trunk", "primary", "secondary", "tertiary")
        line(link.q, (70, 70, 76) if major else (42, 42, 46), 1)
    for l in lines_out:
        rgb = tuple(int(l["color"][i:i + 2], 16) for i in (0, 2, 4))
        p = np.array(l["path"])
        cum = cumulative(p)
        hid = np.zeros(len(p), bool)
        for a, b in l["hidden"]:
            hid |= (cum >= a) & (cum <= b)
        for k0, k1 in runs_of(~hid):
            line(p[k0:k1 + 1, :2], rgb, 2)
        for k0, k1 in runs_of(hid):
            line(p[k0:k1 + 1, :2], tuple(c // 3 for c in rgb), 1)
    for s in stops:
        c = px(np.array([[s["x"], s["y"]]]))[0].astype(int)
        img[max(c[1] - 1, 0):c[1] + 2, max(c[0] - 1, 0):c[0] + 2] = (255, 255, 255) if s["shelter"] else (170, 170, 170)
    bc.write_png(path, img)
    log("apercu", path)


# ---------------------------------------------------------------- sortie

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", default="cache")
    ap.add_argument("--out")
    ap.add_argument("--preview")
    ap.add_argument("--survey", action="store_true")
    a = ap.parse_args()
    import build_grenoble_courses as bc
    gtfs = Gtfs(fetch_gtfs(a.cache), SERVICE_DAY)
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
    net = bc.Network(a.cache, ter)
    if a.survey:
        survey(gtfs, net)
        return
    if not a.out:
        ap.error("--out est demande (ou --survey)")
    matcher = Matcher(net, ter)
    buildings, btree = load_buildings(a.cache)
    routes = sorted((r for r in gtfs.routes.values() if r["route_type"] == "3" and r["network_id"] in NETWORKS),
                    key=line_rank)
    order = {r["route_short_name"]: line_rank(r) for r in routes}
    lines_out, markers = [], {}
    for r in routes:
        pats = choose_patterns(gtfs, r["route_id"])
        if not pats:
            continue
        line_markers = {}
        line_out, in_city = build_line(r, pats, gtfs, matcher, ter, buildings, line_markers)
        if in_city < MIN_IN_CITY_M:
            log(f"     {r['route_short_name']} laissee de cote : {in_city:.0f} m dans la ville")
            continue
        lines_out.append(line_out)
        for sid, m in line_markers.items():
            if sid in markers:
                for ref in m["lines"]:
                    if ref not in markers[sid]["lines"]:
                        markers[sid]["lines"].append(ref)
                markers[sid]["networks"] |= m["networks"]
            else:
                markers[sid] = m
    stops = finish_markers(markers, buildings, btree, lambda ref: order.get(ref, (9, 0, ref)), ter.z0)
    log(f"{len(lines_out)} lignes, {sum(l['buses'] for l in lines_out)} bus, {len(stops)} poteaux d'arret dans la ville "
        f"({sum(s['shelter'] for s in stops)} avec abri)")
    out = {
        "format": "NOSSEN Grenoble bus 1",
        "note": "metres est / nord depuis la place Victor-Hugo, hauteur au-dessus de l'origine de la carte ; "
                "lines[].path = la boucle d'une ligne (aller, demi-tour, retour, demi-tour), sur le trajet du bus (a "
                "droite de l'axe de la rue) ; split = debut du retour ; halts = [abscisse ou la tete du bus s'arrete, "
                "attente, arret, rabattement vers le trottoir (m)] ; hidden = bouts ou le bus n'est pas dessine (hors de la ville, tunnels) ; termini = "
                "girouette du retour, puis de l'aller ; stops = poteaux (pied, sens du bus, cote du trottoir)",
        "sources": "lignes, traces, arrets et frequences : GTFS du reseau M reso (Mobilites M - Metropole Grenobloise), "
                   "via la Mobility Database (MobilityData), service du 2 juin 2026 ; rues de la carte (c) contributeurs "
                   "OpenStreetMap (ODbL) via Overture Maps Foundation ; relief Copernicus DEM GLO-30",
        "dwellS": DWELL_S, "layoverS": LAYOVER_S, "vmaxMps": VMAX, "accelMps2": ACCEL, "brakeMps2": BRAKE,
        "lines": lines_out, "stops": stops,
    }
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    with open(a.out + ".part", "w", encoding="utf-8") as f:
        json.dump(out, f, ensure_ascii=False, separators=(",", ":"))
    os.replace(a.out + ".part", a.out)
    log(f"ecrit {a.out} : {len(lines_out)} lignes ({os.path.getsize(a.out) // 1024} Ko)")
    if a.preview:
        preview(a.preview, net, lines_out, stops, ter.z0)


if __name__ == "__main__":
    main()
