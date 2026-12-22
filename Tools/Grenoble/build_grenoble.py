#!/usr/bin/env python3
"""Grenoble pour NOSSEN : relief, routes, eau et batiments -> un maillage binaire (.mfgeo) lu par AMFGrenobleMap.

Donnees :
  - Routes, ponts, eau, batiments (et emplacement des lampadaires, deduit des routes) : (c) contributeurs OpenStreetMap (ODbL), via Overture Maps Foundation.
  - Relief : Copernicus DEM GLO-30 (c) DLR e.V. 2010-2014 et (c) Airbus Defence and Space GmbH 2014-2018,
    fourni sous licence COPERNICUS par l'Union europeenne et l'ESA.

Usage :
  python build_grenoble.py --cache cache --out ../../Content/NossenData/Grenoble/grenoble.mfgeo [--preview apercu.png]

Repere du jeu : origine place Victor-Hugo, X = est, Y = sud (Unreal est main gauche), Z = altitude - altitude de
l'origine, en centimetres.
"""
import argparse, hashlib, math, os, struct, sys, time, urllib.request

import numpy as np
import pyarrow.parquet as pq
import shapely
from shapely.geometry import box, Polygon, MultiPolygon, LineString
from pyproj import Transformer
import mapbox_earcut as earcut
from scipy import ndimage

ORIGIN_LON, ORIGIN_LAT = 5.72430, 45.18895      # place Victor-Hugo
CITY_HALF = 3600.0      # zone detaillee (routes, batiments, eau), en metres autour de l'origine
TERRAIN_HALF = 9000.0   # relief jusqu'aux massifs (Vercors, Chartreuse, Belledonne)
FINE_HALF = 4000.0      # relief fin (25 m) dans cette zone, grossier (100 m) au-dela
GRID = 25.0
COARSE_STEP = 4
TILE = 1000.0
OVERTURE_RELEASE = "release/2026-12-16.0"
DEM_URL = ("https://copernicus-dem-30m.s3.amazonaws.com/Copernicus_DSM_COG_10_N45_00_E005_00_DEM/"
           "Copernicus_DSM_COG_10_N45_00_E005_00_DEM.tif")

ROAD_WIDTH = {  # metres
    "motorway": 22.0, "trunk": 18.0, "primary": 14.0, "secondary": 12.0, "tertiary": 10.0,
    "residential": 8.0, "unclassified": 7.0, "living_street": 6.0, "pedestrian": 7.0,
    "service": 5.0, "track": 4.0, "unknown": 6.0,
}
ROAD_LIFT = {  # au-dessus du relief : les grands axes passent par-dessus aux carrefours
    "motorway": 0.20, "trunk": 0.19, "primary": 0.18, "secondary": 0.17, "tertiary": 0.16,
    "residential": 0.15, "unclassified": 0.15, "living_street": 0.14, "pedestrian": 0.14,
    "service": 0.13, "track": 0.13, "unknown": 0.14,
}
# Lampadaires : un tous les LAMP_SPACING metres, en quinconce gauche/droite, toujours allumes dans le jeu.
LAMP_SPACING = {
    "motorway": 32.0, "trunk": 30.0, "primary": 26.0, "secondary": 26.0, "tertiary": 28.0,
    "residential": 30.0, "unclassified": 32.0, "living_street": 26.0, "pedestrian": 22.0,
}
LAMP_RANK = {c: i for i, c in enumerate(LAMP_SPACING)}   # les grands axes d'abord
LAMP_HEIGHT = {"motorway": 9.0, "trunk": 9.0, "primary": 8.0, "secondary": 8.0}   # au-dessus de la chaussee
LAMP_HEIGHT_DEFAULT = 7.0
LAMP_MIN_GAP = 12.0     # deux lampadaires jamais plus proches que ca (carrefours)
MATERIALS = ["terrain", "road", "wall", "roof", "water"]
MAT = {name: i for i, name in enumerate(MATERIALS)}
COLLIDES = {"terrain": 1, "road": 1, "wall": 1, "roof": 1, "water": 0}

L93 = Transformer.from_crs("EPSG:4326", "EPSG:2154", always_xy=True)
WGS = Transformer.from_crs("EPSG:2154", "EPSG:4326", always_xy=True)
E0, N0 = L93.transform(ORIGIN_LON, ORIGIN_LAT)


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


# ---------------------------------------------------------------- donnees

def lonlat_bounds(half):
    xs = np.array([-half, half, half, -half]) + E0
    ys = np.array([-half, -half, half, half]) + N0
    lon, lat = WGS.transform(xs, ys)
    return min(lon), min(lat), max(lon), max(lat)


def fetch(cache):
    os.makedirs(cache, exist_ok=True)
    dem = os.path.join(cache, "dem_N45E005.tif")
    if not os.path.exists(dem):
        log("telechargement du relief Copernicus")
        urllib.request.urlretrieve(DEM_URL, dem + ".part")
        os.replace(dem + ".part", dem)
    wanted = {"buildings": ("buildings", "building", ["id", "geometry", "height", "num_floors", "class", "is_underground"]),
              "roads": ("transportation", "segment", ["id", "geometry", "subtype", "class", "road_flags"]),
              "water": ("base", "water", ["id", "geometry", "subtype", "class"])}
    missing = [k for k in wanted if not os.path.exists(os.path.join(cache, k + ".parquet"))]
    if missing:
        import pyarrow.dataset as ds, pyarrow.fs as pafs
        proxy = os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy")
        fs = pafs.S3FileSystem(anonymous=True, region="us-west-2", proxy_options=proxy) if proxy else \
            pafs.S3FileSystem(anonymous=True, region="us-west-2")
        W, S, E, N = lonlat_bounds(CITY_HALF + 200.0)
        for key in missing:
            theme, typ, cols = wanted[key]
            log("telechargement Overture", theme, typ)
            d = ds.dataset(f"overturemaps-us-west-2/{OVERTURE_RELEASE}/theme={theme}/type={typ}/", filesystem=fs, format="parquet")
            b = lambda k: ds.field(("bbox", k))
            t = d.to_table(columns=cols, filter=(b("xmin") < E) & (b("xmax") > W) & (b("ymin") < N) & (b("ymax") > S))
            pq.write_table(t, os.path.join(cache, key + ".parquet"))
            log(" ", t.num_rows, "elements")
    return dem


def project_geom(g):
    def f(xy):
        e, n = L93.transform(xy[:, 0], xy[:, 1])
        return np.c_[np.asarray(e) - E0, np.asarray(n) - N0]
    return shapely.transform(g, f)


# ---------------------------------------------------------------- relief

class Terrain:
    def __init__(self, dem_path, water_polys):
        import rasterio
        n = int(round(2 * TERRAIN_HALF / GRID)) + 1
        self.n = n
        self.axis = -TERRAIN_HALF + GRID * np.arange(n)
        gx, gy = np.meshgrid(self.axis, self.axis)          # [j (nord), i (est)]
        lon, lat = WGS.transform(gx + E0, gy + N0)
        with rasterio.open(dem_path) as d:
            dem = d.read(1).astype(np.float64)
            t = d.transform
        col = (lon - t.c) / t.a - 0.5
        row = (lat - t.f) / t.e - 0.5
        z = ndimage.map_coordinates(dem, [row, col], order=1, mode="nearest")
        # Copernicus est un modele de SURFACE (toits, arbres) : une ouverture morphologique de 175 m enleve
        # les bosses plus etroites que ca (immeubles, bosquets) sans toucher aux pentes, puis on lisse.
        z = ndimage.grey_opening(z, size=(7, 7))
        z = ndimage.gaussian_filter(z, sigma=1.2)
        self.raw = z.copy()
        # Lit des rivieres creuse de 2 m sous la surface d'eau.
        if water_polys:
            inside = np.zeros(z.shape, bool)
            for p in water_polys:
                minx, miny, maxx, maxy = p.bounds
                i0, i1 = np.searchsorted(self.axis, [minx, maxx])
                j0, j1 = np.searchsorted(self.axis, [miny, maxy])
                if i1 <= i0 or j1 <= j0:
                    continue
                sx, sy = np.meshgrid(self.axis[i0:i1], self.axis[j0:j1])
                inside[j0:j1, i0:i1] |= shapely.contains_xy(p, sx, sy)
            z = np.where(inside, z - 2.0, z)
        self.z = z
        self.z0 = float(self.height(np.array([0.0]), np.array([0.0]))[0])

    def height(self, x, y, surface=False):
        """Altitude exactement sur les triangles du maillage fin (meme diagonale)."""
        z = self.raw if surface else self.z
        fx = (np.asarray(x, float) + TERRAIN_HALF) / GRID
        fy = (np.asarray(y, float) + TERRAIN_HALF) / GRID
        i = np.clip(np.floor(fx).astype(int), 0, self.n - 2)
        j = np.clip(np.floor(fy).astype(int), 0, self.n - 2)
        u = np.clip(fx - i, 0, 1)
        v = np.clip(fy - j, 0, 1)
        z00, z10, z11, z01 = z[j, i], z[j, i + 1], z[j + 1, i + 1], z[j + 1, i]
        a = z00 + u * (z10 - z00) + v * (z11 - z10)
        b = z00 + v * (z01 - z00) + u * (z11 - z01)
        return np.where(u >= v, a, b)

    def normals(self):
        gy, gx = np.gradient(self.z, GRID)
        n = np.stack([-gx, -gy, np.ones_like(gx)], -1)
        return n / np.linalg.norm(n, axis=-1, keepdims=True)


# ---------------------------------------------------------------- maillage

class Mesh:
    """Sections par (dalle, materiau). Coordonnees du jeu en metres jusqu'a l'ecriture."""
    def __init__(self):
        self.sections = {}

    def get(self, tile, mat):
        key = (tile, mat)
        if key not in self.sections:
            self.sections[key] = {"p": [], "n": [], "uv": [], "t": [], "count": 0}
        return self.sections[key]

    def add(self, tile, mat, pos, nrm, uv, tris, want_normals):
        """pos (k,3) en metres (x est, y nord, z), tris (m,3) ; want_normals (m,3) orientation exterieure voulue."""
        s = self.get(tile, MAT[mat])
        tris = np.asarray(tris, np.int64).reshape(-1, 3)
        if len(tris) == 0:
            return
        ue = to_ue(pos)
        e1 = ue[tris[:, 1]] - ue[tris[:, 0]]
        e2 = ue[tris[:, 2]] - ue[tris[:, 0]]
        wn = np.asarray(want_normals, float).reshape(-1, 3)
        wn_ue = np.stack([wn[:, 0], -wn[:, 1], wn[:, 2]], -1)
        flip = np.einsum("ij,ij->i", np.cross(e1, e2), wn_ue) > 0     # Unreal : face avant = produit vectoriel oppose
        tris = tris.copy()
        tris[flip] = tris[flip][:, [0, 2, 1]]
        s["p"].append(ue)
        nn = np.asarray(nrm, float)
        s["n"].append(np.stack([nn[:, 0], -nn[:, 1], nn[:, 2]], -1))
        s["uv"].append(np.asarray(uv, float))
        s["t"].append(tris + s["count"])
        s["count"] += len(pos)


Z0 = 0.0


def to_ue(p):
    p = np.asarray(p, float)
    return np.stack([p[:, 0] * 100.0, -p[:, 1] * 100.0, (p[:, 2] - Z0) * 100.0], -1)


def tile_of(x, y):
    return (int(math.floor(x / TILE)), int(math.floor(y / TILE)))


def build_terrain(mesh, ter):
    nrm = ter.normals()
    n = ter.n
    cells = int(round(TILE / GRID))
    tiles = int(round(2 * TERRAIN_HALF / TILE))
    for tj in range(tiles):
        for ti in range(tiles):
            x0 = -TERRAIN_HALF + ti * TILE
            y0 = -TERRAIN_HALF + tj * TILE
            fine = (abs(x0 + TILE / 2) < FINE_HALF) and (abs(y0 + TILE / 2) < FINE_HALF)
            step = 1 if fine else COARSE_STEP
            idx = np.arange(0, cells + 1, step)
            I = ti * cells + idx
            J = tj * cells + idx
            m = len(idx)
            jj, ii = np.meshgrid(J, I, indexing="ij")
            pos = np.stack([ter.axis[ii], ter.axis[jj], ter.z[jj, ii]], -1).reshape(-1, 3)
            nr = nrm[jj, ii].reshape(-1, 3)
            uv = pos[:, :2] / 20.0
            k = np.arange(m * m).reshape(m, m)
            a, b, c, d = k[:-1, :-1].ravel(), k[:-1, 1:].ravel(), k[1:, 1:].ravel(), k[1:, :-1].ravel()
            tris = np.concatenate([np.stack([a, b, c], -1), np.stack([a, c, d], -1)])
            tile = tile_of(x0 + 1, y0 + 1)
            mesh.add(tile, "terrain", pos, nr, uv, tris, np.tile([0, 0, 1.0], (len(tris), 1)))
            # Jupes de 30 m sur les bords : pas de fente visible entre dalles fines et grossieres.
            for edge in (k[0, :], k[-1, :], k[:, 0], k[:, -1]):
                top = pos[edge]
                bot = top.copy(); bot[:, 2] -= 30.0
                sp = np.concatenate([top, bot])
                q = len(edge)
                t1 = np.stack([np.arange(q - 1), np.arange(1, q), np.arange(1, q) + q], -1)
                t2 = np.stack([np.arange(q - 1), np.arange(1, q) + q, np.arange(q - 1) + q], -1)
                st = np.concatenate([t1, t2])
                centre = np.array([x0 + TILE / 2, y0 + TILE / 2])
                mid = (sp[st[:, 0], :2] + sp[st[:, 1], :2]) / 2 - centre
                wn = np.concatenate([mid / np.maximum(np.linalg.norm(mid, axis=1, keepdims=True), 1e-6), np.zeros((len(st), 1))], 1)
                mesh.add(tile, "terrain", sp, np.concatenate([nr[edge], nr[edge]]), sp[:, :2] / 20.0, st, wn)


def range_mask(frac, flags, name):
    m = np.zeros(len(frac), bool)
    for f in flags or []:
        if name in (f.get("values") or []):
            btw = f.get("between")
            if btw is None:
                m[:] = True
            else:
                m |= (frac >= btw[0]) & (frac <= btw[1])
    return m


def road_lamps(q, d, t, h, br, w, cl, ter, first_side, run):
    """Lampadaires le long d'un morceau de route : [rang, est, nord, pied, hauteur, cap UE, pont, morceau]."""
    s = LAMP_SPACING[cl]
    L = d[-1]
    if L < s * 0.5:
        return []
    ds = np.arange(s * 0.5, max(L - 3.0, s * 0.5) + 1e-6, s)
    x, y = np.interp(ds, d, q[:, 0]), np.interp(ds, d, q[:, 1])
    tx, ty = np.interp(ds, d, t[:, 0]), np.interp(ds, d, t[:, 1])
    tn = np.maximum(np.hypot(tx, ty), 1e-9)
    nx, ny = -ty / tn, tx / tn
    hz = np.interp(ds, d, h)
    on_bridge = np.interp(ds, d, br.astype(float)) > 0.5
    side = np.where((np.arange(len(ds)) + first_side) % 2 == 0, 1.0, -1.0)
    off = np.where(on_bridge, w / 2 - 0.4, w / 2 + 0.8)
    px, py = x + side * nx * off, y + side * ny * off
    ground = ter.height(px, py) - 0.3
    base = np.where(on_bridge, hz - 0.05, ground)
    head = hz + LAMP_HEIGHT.get(cl, LAMP_HEIGHT_DEFAULT)
    height = np.maximum(head - base, 4.0)
    # Le bras pointe vers l'axe de la route ; cap Unreal (Y = sud).
    dx, dy = -side * nx, -side * ny
    yaw = np.degrees(np.arctan2(-dy, dx))
    ok = on_bridge | ((hz - ground) < 6.0)     # pas de poteau de 15 m au pied d'un viaduc non marque
    rows = np.stack([np.full(len(ds), LAMP_RANK[cl], float), px, py, base, height, yaw,
                     on_bridge.astype(float), np.full(len(ds), run, float)], -1)
    return list(rows[ok])


def build_roads(mesh, ter, table, lamps, surfaces, on_ribbon=None):
    geoms = shapely.from_wkb(table.column("geometry").to_pylist())
    subtype = table.column("subtype").to_pylist()
    klass = table.column("class").to_pylist()
    flags = table.column("road_flags").to_pylist()
    spawn = None
    count = 0
    road_ids = table.column("id").to_pylist() if on_ribbon else (None for _ in geoms)
    for rid, g, st, cl, fl in zip(road_ids, geoms, subtype, klass, flags):
        if st != "road" or g is None or g.geom_type != "LineString":
            continue
        cl = cl or "unknown"
        if cl not in ROAD_WIDTH:
            continue
        w = ROAD_WIDTH[cl]
        lift = ROAD_LIFT[cl]
        line = shapely.segmentize(project_geom(g), 6.0)
        p = np.asarray(line.coords)[:, :2]
        if len(p) < 2:
            continue
        seg = np.linalg.norm(np.diff(p, axis=0), axis=1)
        dist = np.concatenate([[0], np.cumsum(seg)])
        if dist[-1] < 1.0:
            continue
        frac = dist / dist[-1]
        tunnel = range_mask(frac, fl, "is_tunnel") | range_mask(frac, fl, "is_covered")
        bridge = range_mask(frac, fl, "is_bridge")
        inside = (np.abs(p[:, 0]) < CITY_HALF) & (np.abs(p[:, 1]) < CITY_HALF)
        keep = inside & ~tunnel
        # Morceaux continus a garder.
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
                # Tablier de pont : droit d'une rive a l'autre, jamais sous la surface du terrain d'origine.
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
            if on_ribbon is not None:
                on_ribbon(rid, cl, w, q, dq, br, left, right, h)
            if mesh is None:  # standalone asphalt overlays: exact geometry, no base map or lamp work
                continue
            m = len(q)
            pos = np.concatenate([np.c_[left, h], np.c_[right, h]])
            uv = np.concatenate([np.c_[np.zeros(m), dq / w], np.c_[np.ones(m), dq / w]])
            i = np.arange(m - 1)
            tris = np.concatenate([np.stack([i, i + 1, i + 1 + m], -1), np.stack([i, i + 1 + m, i + m], -1)])
            tile = tile_of(*q[len(q) // 2])
            up = np.tile([0, 0, 1.0], (len(pos), 1))
            mesh.add(tile, "road", pos, up, uv, tris, np.tile([0, 0, 1.0], (len(tris), 1)))
            # Disques aux extremites : les carrefours n'ont pas de trou.
            for c, hz in ((q[0], h[0]), (q[-1], h[-1])):
                ang = np.linspace(0, 2 * np.pi, 11)[:-1]
                ring = c + np.stack([np.cos(ang), np.sin(ang)], -1) * w / 2
                dp = np.concatenate([[c], ring])
                dpos = np.c_[dp, np.full(len(dp), hz)]
                dt = np.stack([np.zeros(10, int), np.arange(1, 11), np.r_[np.arange(2, 11), 1]], -1)
                mesh.add(tile_of(*c), "road", dpos, np.tile([0, 0, 1.0], (len(dpos), 1)),
                         np.c_[(dp[:, 0] - c[0]) / w + 0.5, (dp[:, 1] - c[1]) / w], dt, np.tile([0, 0, 1.0], (10, 1)))
            surfaces.append(LineString(q).buffer(w / 2))
            if cl in LAMP_SPACING:
                lamps.extend(road_lamps(q, dq - dq[0], t, h, br, w, cl, ter, count % 2, len(surfaces) - 1))
            count += 1
            if cl in ("primary", "secondary", "tertiary") and not br.any():
                mid = len(q) // 2
                d = np.hypot(*q[mid])
                if spawn is None or d < spawn[0]:
                    spawn = (d, q[mid], h[mid], math.degrees(math.atan2(-t[mid, 1], t[mid, 0])))
    log("routes :", count, "morceaux")
    return spawn


def polygons_of(g):
    if g is None:
        return []
    if g.geom_type == "Polygon":
        return [g]
    if g.geom_type == "MultiPolygon":
        return list(g.geoms)
    return []


def build_water(mesh, ter, polys):
    n = 0
    for p in polys:
        minx, miny, maxx, maxy = p.bounds
        for cx in np.arange(math.floor(minx / 200) * 200, maxx, 200):
            for cy in np.arange(math.floor(miny / 200) * 200, maxy, 200):
                piece = p.intersection(box(cx, cy, cx + 200, cy + 200))
                for q in polygons_of(piece) if piece.geom_type != "GeometryCollection" else \
                        [g for g in piece.geoms if g.geom_type == "Polygon"]:
                    if q.area < 4:
                        continue
                    sx, sy = np.meshgrid(np.arange(cx, cx + 200, 10.0), np.arange(cy, cy + 200, 10.0))
                    ins = shapely.contains_xy(q, sx, sy)
                    pts = (sx[ins], sy[ins]) if ins.any() else tuple(np.asarray(q.exterior.coords)[:, :2].T)
                    level = float(np.median(ter.height(*pts, surface=True))) + 0.05
                    tri_poly(mesh, q, level, "water", tile_of(cx + 100, cy + 100), scale=20.0)
                    n += 1
    log("eau :", n, "morceaux")


def tri_poly(mesh, poly, z, mat, tile, scale):
    poly = shapely.geometry.polygon.orient(poly, 1.0)
    rings = [np.asarray(poly.exterior.coords)[:-1, :2]] + [np.asarray(r.coords)[:-1, :2] for r in poly.interiors]
    rings = [r for r in rings if len(r) >= 3]
    if not rings:
        return
    verts = np.concatenate(rings)
    ends = np.cumsum([len(r) for r in rings]).astype(np.uint32)
    idx = earcut.triangulate_float64(verts, ends)
    if len(idx) == 0:
        return
    pos = np.c_[verts, np.full(len(verts), z)]
    mesh.add(tile, mat, pos, np.tile([0, 0, 1.0], (len(pos), 1)), verts / scale, idx.reshape(-1, 3),
             np.tile([0, 0, 1.0], (len(idx) // 3, 1)))


CLASS_HEIGHT = {
    "house": 7.5, "detached": 7.5, "semidetached_house": 7.5, "bungalow": 5.0, "terrace": 9.0,
    "apartments": 17.0, "residential": 15.0, "dormitory": 15.0,
    "commercial": 13.0, "retail": 9.0, "office": 18.0, "hotel": 18.0,
    "industrial": 10.0, "warehouse": 10.0, "manufacture": 11.0,
    "garage": 3.0, "garages": 3.0, "shed": 3.0, "carport": 3.0, "hut": 3.0, "roof": 4.5, "kiosk": 3.0,
    "church": 20.0, "cathedral": 28.0, "chapel": 9.0,
    "school": 12.0, "university": 16.0, "college": 14.0, "hospital": 20.0, "public": 13.0, "civic": 13.0,
    "government": 14.0, "train_station": 14.0, "stadium": 18.0, "sports_hall": 11.0,
}


# Hauteurs mesurees de quelques reperes, en metres au-dessus du sol, par identifiant Overture (OVERTURE_RELEASE).
# Source : LiDAR HD de l'IGN (Geoplateforme, survol d'aout 2021), modele de surface moins sol, relu a 1 m ; la valeur
# est celle sous laquelle se trouvent 95 % des points de l'emprise (haut du toit, sans fleche ni antenne isolee).
# Exception : la tour Perret, dont le LiDAR manque la pointe (84,6 m), garde ses 95 m publies
# (https://pop.culture.gouv.fr/notice/merimee/PA00117204).
# Poste Chavant, hotel de ville, palais de justice et marche de gros n'y sont pas : une tour ou un volume haut sur un
# socle bas partage une seule emprise, et une seule hauteur y serait fausse. Il leur faut plusieurs volumes.
LANDMARK_HEIGHT = {
    "ecbd7cb0-5c70-4567-9ef1-cdd0cd9e3a68": 92.1,   # tour Vercors (Trois Tours)
    "9f2ccc6a-b6a2-4955-b610-5aaa38702442": 92.7,   # tour Mont-Blanc (Trois Tours)
    "c151b59d-c4c2-46f4-ae43-c9a5b83063c1": 91.9,   # tour Belledonne (Trois Tours)
    "ba5d3048-4b38-4141-8f66-92902b5be795": 95.0,   # tour Perret (cote publiee)
    "488dab7e-7947-46fb-956d-1a04eb68c3c6": 65.3,   # cheminee de la chaufferie de la Poterne
    "b48bbc16-3bd2-43ae-8227-d1cad6a9b1a3": 22.1,   # tour de l'Isle
    "bc1d5415-4b2e-48eb-b67a-f3d2c731d454": 20.0,   # palais du Parlement du Dauphine
    "c4c29892-d0d0-4239-8831-a2a13d3475bf": 22.3,   # prefecture, place de Verdun
    "b3fb21ab-0a7b-4590-8a4f-a557072af847": 26.5,   # Grand Theatre
    "4592ed54-714c-4f87-9061-100c27174f0d": 20.3,   # musee de Grenoble
    "39ff729d-c6a4-4d7c-950f-1161733e2184": 13.7,   # halle Sainte-Claire
    "8e9d4b2a-2ca7-4a94-bc71-c1cb5fb2b4b2": 12.0,   # la Casemate
    "397b006a-bbc6-44ca-80d8-32139b7f8b51": 12.5,   # la Belle Electrique
    "701fe699-fbf1-4acb-a71c-ed2e168025b0": 46.0,   # Village Olympique, cinq tours notees 60 m dans OpenStreetMap
    "4c33c8d8-c320-4508-9e91-73e0aeed15da": 46.1,
    "02648fa2-2e9f-4baf-9ce7-f80a607cef51": 46.0,
    "2553bb17-3596-4409-b4ea-177f745a730d": 45.9,
    "a62dfbe5-bc2d-49cf-b4a1-7d852514862e": 45.5,
}


def building_height(row_h, floors, cls, area, cx, cy, bid):
    if bid in LANDMARK_HEIGHT:
        return LANDMARK_HEIGHT[bid]
    jitter = 0.85 + 0.3 * (int(hashlib.md5(bid.encode()).hexdigest()[:6], 16) / 0xFFFFFF)
    if row_h is not None and not math.isnan(row_h) and row_h > 2.0:
        return float(row_h)
    if floors is not None and not math.isnan(floors) and floors > 0:
        return float(floors) * 3.1 + 1.0
    if cls in CLASS_HEIGHT:
        return CLASS_HEIGHT[cls] * jitter
    central = math.hypot(cx, cy) < 1600.0     # centre ancien : immeubles de 5 a 7 etages
    if area < 25:
        h = 3.0
    elif area < 110:
        h = 8.0
    elif area < 400:
        h = 19.0 if central else 12.0
    else:
        h = 21.0 if central else 15.0
    return h * jitter


def place_lamps(cands, footprints, water, surfaces):
    """Ecarte les lampadaires dans un batiment, dans l'eau (hors pont), sur une autre chaussee ou trop proches."""
    if not cands:
        return np.zeros((0, 8))
    c = np.array(cands)
    c = c[np.argsort(c[:, 0], kind="stable")]
    pts = shapely.points(c[:, 1], c[:, 2])
    bad = np.zeros(len(c), bool)
    reasons = {}
    if footprints:
        i, _ = shapely.STRtree(footprints).query(shapely.buffer(pts, 0.5), predicate="intersects")
        m = np.zeros(len(c), bool); m[i] = True
        reasons["batiment"] = int((m & ~bad).sum()); bad |= m
    if water:
        i, _ = shapely.STRtree(water).query(pts, predicate="intersects")
        m = np.zeros(len(c), bool); m[i] = True
        m &= c[:, 6] < 0.5
        reasons["eau"] = int((m & ~bad).sum()); bad |= m
    if surfaces:
        i, j = shapely.STRtree(surfaces).query(pts, predicate="intersects")
        other = j != c[i, 7].astype(int)
        m = np.zeros(len(c), bool); m[i[other]] = True
        reasons["chaussee"] = int((m & ~bad).sum()); bad |= m
    keep, grid, gap2, close = [], {}, LAMP_MIN_GAP ** 2, 0
    for k in np.nonzero(~bad)[0]:
        x, y = c[k, 1], c[k, 2]
        gx, gy = int(math.floor(x / LAMP_MIN_GAP)), int(math.floor(y / LAMP_MIN_GAP))
        if any((ox - x) ** 2 + (oy - y) ** 2 < gap2
               for i in (gx - 1, gx, gx + 1) for j in (gy - 1, gy, gy + 1) for ox, oy in grid.get((i, j), ())):
            close += 1
            continue
        grid.setdefault((gx, gy), []).append((x, y))
        keep.append(k)
    reasons["trop proche"] = close
    out = c[keep]
    log("lampadaires :", len(out), "sur", len(c), "candidats ; ecartes :",
        ", ".join(f"{k} {v}" for k, v in reasons.items()))
    return out


def build_buildings(mesh, ter, table):
    geoms = shapely.from_wkb(table.column("geometry").to_pylist())
    hs = table.column("height").to_pylist()
    fl = table.column("num_floors").to_pylist()
    cl = table.column("class").to_pylist()
    ug = table.column("is_underground").to_pylist()
    ids = table.column("id").to_pylist()
    footprints = []
    n = 0
    for g, h, f, c, u, bid in zip(geoms, hs, fl, cl, ug, ids):
        if u:
            continue
        for poly in polygons_of(g):
            poly = project_geom(poly)
            cx, cy = poly.centroid.x, poly.centroid.y
            if abs(cx) > CITY_HALF or abs(cy) > CITY_HALF or poly.area < 8:
                continue
            poly = poly.simplify(0.25)
            if poly.is_empty or poly.geom_type != "Polygon" or not poly.is_valid:
                continue
            poly = shapely.geometry.polygon.orient(poly, 1.0)
            footprints.append(poly)
            ext = np.asarray(poly.exterior.coords)[:-1, :2]
            gz = ter.height(ext[:, 0], ext[:, 1])
            base = float(gz.min()) - 0.4
            top = float(gz.max()) + building_height(h, f, c, poly.area, cx, cy, bid)
            tile = tile_of(cx, cy)
            # Murs : un quad par arete, normale vers l'exterieur (a droite du sens de parcours).
            P, N, UV, T, WN = [], [], [], [], []
            base_i = 0
            for ring in [ext] + [np.asarray(r.coords)[:-1, :2] for r in poly.interiors]:
                if len(ring) < 3:
                    continue
                a, b = ring, np.roll(ring, -1, axis=0)
                d = b - a
                L = np.linalg.norm(d, axis=1)
                ok = L > 0.05
                a, b, d, L = a[ok], b[ok], d[ok], L[ok]
                out = np.stack([d[:, 1], -d[:, 0]], -1) / L[:, None]
                u0 = np.concatenate([[0], np.cumsum(L)[:-1]]) / 3.0
                u1 = u0 + L / 3.0
                k = len(a)
                quad = np.stack([np.c_[a, np.full(k, base)], np.c_[b, np.full(k, base)],
                                 np.c_[b, np.full(k, top)], np.c_[a, np.full(k, top)]], 1).reshape(-1, 3)
                nq = np.repeat(np.c_[out, np.zeros(k)], 4, axis=0)
                vh = (top - base) / 3.0
                uvq = np.stack([np.c_[u0, np.zeros(k)], np.c_[u1, np.zeros(k)], np.c_[u1, np.full(k, vh)],
                                np.c_[u0, np.full(k, vh)]], 1).reshape(-1, 2)
                o = base_i + 4 * np.arange(k)
                T.append(np.concatenate([np.stack([o, o + 1, o + 2], -1), np.stack([o, o + 2, o + 3], -1)]))
                WN.append(np.concatenate([np.c_[out, np.zeros(k)]] * 2))
                P.append(quad); N.append(nq); UV.append(uvq)
                base_i += 4 * k
            if P:
                mesh.add(tile, "wall", np.concatenate(P), np.concatenate(N), np.concatenate(UV), np.concatenate(T), np.concatenate(WN))
            tri_poly(mesh, poly, top, "roof", tile, scale=6.0)
            n += 1
    log("batiments :", n)
    lost = sorted(set(LANDMARK_HEIGHT) - set(ids))
    if lost:
        log("ATTENTION : reperes absents des donnees, hauteur mesuree non appliquee :", ", ".join(lost))
    return footprints


def write(mesh, path, spawn, z0, lamps):
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    keys = sorted(mesh.sections)
    total_v = total_t = 0
    with open(path + ".part", "wb") as f:
        f.write(b"MFGM")
        f.write(struct.pack("<I", 2))
        f.write(struct.pack("<3d", ORIGIN_LAT, ORIGIN_LON, z0))
        f.write(struct.pack("<4f", spawn[1][0] * 100.0, -spawn[1][1] * 100.0, (spawn[2] - z0) * 100.0 + 60.0, spawn[3]))
        f.write(struct.pack("<I", len(MATERIALS)))
        for name in MATERIALS:
            b = name.encode()
            f.write(struct.pack("<B", len(b))); f.write(b)
            f.write(struct.pack("<B", COLLIDES[name]))
        f.write(struct.pack("<I", len(keys)))
        for (tile, mat) in keys:
            s = mesh.sections[(tile, mat)]
            p = np.concatenate(s["p"]).astype("<f4")
            n = np.clip(np.round(np.concatenate(s["n"]) * 127), -127, 127).astype("<i1")
            uv = np.concatenate(s["uv"]).astype("<f4")
            t = np.concatenate(s["t"]).astype("<u4")
            f.write(struct.pack("<iiII", tile[0], tile[1], mat, len(p)))
            f.write(p.tobytes()); f.write(n.tobytes()); f.write(uv.tobytes())
            f.write(struct.pack("<I", t.size)); f.write(t.tobytes())
            total_v += len(p); total_t += len(t)
        # Version 2 : lampadaires. Pied (x, y, z en cm, repere du jeu), hauteur en cm, cap en degres.
        lp = np.stack([lamps[:, 1] * 100.0, -lamps[:, 2] * 100.0, (lamps[:, 3] - z0) * 100.0,
                       lamps[:, 4] * 100.0, lamps[:, 5]], -1).astype("<f4")
        f.write(struct.pack("<I", len(lp))); f.write(lp.tobytes())
    os.replace(path + ".part", path)
    log(f"ecrit {path} : {len(keys)} sections, {total_v} sommets, {total_t} triangles, "
        f"{len(lamps)} lampadaires, {os.path.getsize(path) / 1e6:.1f} Mo")


def preview(path, ter, table_b, table_r, polys_w, lamps):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.collections import PolyCollection, LineCollection
    fig, ax = plt.subplots(figsize=(11, 11), dpi=110)
    ls = matplotlib.colors.LightSource(azdeg=315, altdeg=40)
    ax.imshow(ls.hillshade(ter.z, vert_exag=2, dx=GRID, dy=GRID)[::-1], cmap="gray",
              extent=[-TERRAIN_HALF, TERRAIN_HALF, -TERRAIN_HALF, TERRAIN_HALF], alpha=0.9)
    ws = [np.asarray(p.exterior.coords)[:, :2] for p in polys_w]
    ax.add_collection(PolyCollection(ws, facecolor="#2a6fb0", edgecolor="none"))
    lines = []
    for g, st, cl in zip(shapely.from_wkb(table_r.column("geometry").to_pylist()), table_r.column("subtype").to_pylist(),
                         table_r.column("class").to_pylist()):
        if st == "road" and (cl or "unknown") in ROAD_WIDTH and g is not None and g.geom_type == "LineString":
            lines.append(np.asarray(project_geom(g).coords)[:, :2])
    ax.add_collection(LineCollection(lines, colors="#e8c27a", linewidths=0.4))
    bs = []
    for g in shapely.from_wkb(table_b.column("geometry").to_pylist()):
        for p in polygons_of(g):
            bs.append(np.asarray(project_geom(p).exterior.coords)[:, :2])
    ax.add_collection(PolyCollection(bs, facecolor="#d0457a", edgecolor="none"))
    ax.scatter(lamps[:, 1], lamps[:, 2], s=0.6, c="#fff2a0", linewidths=0)
    ax.set_xlim(-CITY_HALF - 600, CITY_HALF + 600); ax.set_ylim(-CITY_HALF - 600, CITY_HALF + 600)
    ax.set_title("Grenoble pour NOSSEN : relief, eau, routes, batiments (apercu du generateur)")
    fig.savefig(path, bbox_inches="tight")
    log("apercu", path)


def main():
    global Z0
    ap = argparse.ArgumentParser()
    ap.add_argument("--cache", default="cache")
    ap.add_argument("--out", required=True)
    ap.add_argument("--preview")
    a = ap.parse_args()
    dem = fetch(a.cache)
    tb = pq.read_table(os.path.join(a.cache, "buildings.parquet"))
    tr = pq.read_table(os.path.join(a.cache, "roads.parquet"))
    tw = pq.read_table(os.path.join(a.cache, "water.parquet"))
    water = []
    for g, st in zip(shapely.from_wkb(tw.column("geometry").to_pylist()), tw.column("subtype").to_pylist()):
        if st in ("river", "water", "reservoir", "canal", "lake", "pond"):
            for p in polygons_of(g):
                p = project_geom(p).buffer(0).intersection(box(-CITY_HALF, -CITY_HALF, CITY_HALF, CITY_HALF))
                for q in (polygons_of(p) if p.geom_type != "GeometryCollection" else
                          [g for g in p.geoms if g.geom_type == "Polygon"]):
                    if q.area > 20:
                        water.append(q)
    log("eau :", len(water), "surfaces")
    ter = Terrain(dem, water)
    Z0 = ter.z0
    log(f"relief : {ter.n}x{ter.n} points, origine a {Z0:.1f} m")
    mesh = Mesh()
    build_terrain(mesh, ter)
    lamps, surfaces = [], []
    spawn = build_roads(mesh, ter, tr, lamps, surfaces)
    build_water(mesh, ter, water)
    footprints = build_buildings(mesh, ter, tb)
    lamps = place_lamps(lamps, footprints, water, surfaces)
    write(mesh, a.out, spawn, Z0, lamps)
    if a.preview:
        preview(a.preview, ter, tb, tr, water, lamps)


if __name__ == "__main__":
    main()
