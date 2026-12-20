#!/usr/bin/env python3
"""Build Grenoble road paint using the same Overture/DEM ribbon triangles as the game.

Uses only the existing cached data (no downloads). MFRM v1 is a tiled, visual-only
overlay in UE centimetres. The topology and widths are game data; markings are
plausible authored approximations, not a survey of posted markings/regulations.
"""
import argparse
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path
import math
import os
import struct

import numpy as np
import pyarrow.parquet as pq
import shapely
from shapely.geometry import LineString, Point, box
import build_grenoble as bg
from build_grenoble_circulation import car_rules

CENTRE_CLASSES = {"primary", "secondary", "tertiary", "trunk"}
EDGE_CLASSES = {"motorway", "trunk"}
CROSS_CLASSES = CENTRE_CLASSES | EDGE_CLASSES | {"residential", "unclassified", "living_street"}
TILE = 360.
LIFT = .023
GAP_NEAR_END = 3.5
MIN_CENTRE = 19.
MIN_EDGE = 25.


@dataclass
class Ribbon:
    rid: str
    cls: str
    width: float
    q: np.ndarray
    s: np.ndarray
    bridge: np.ndarray
    left: np.ndarray
    right: np.ndarray
    height: np.ndarray
    geom: LineString

    def tangent(self, at, reach=2.3):
        length = self.s[-1]
        a, b = max(0., at-reach), min(length, at+reach)
        return np.array([np.interp(b,self.s,self.q[:,k])-np.interp(a,self.s,self.q[:,k])
                         for k in (0,1)])


def merge_intervals(items):
    result = []
    for a,b in sorted(items):
        if b <= a:
            continue
        if result and a <= result[-1][1]:
            result[-1] = (result[-1][0], max(result[-1][1],b))
        else:
            result.append((a,b))
    return result


def points_of(geom):
    if geom.is_empty:
        return
    if geom.geom_type == "Point":
        yield geom
    elif geom.geom_type in ("MultiPoint","GeometryCollection"):
        for member in geom.geoms:
            yield from points_of(member)
    # Parallel coincident linework is not a separate junction.


def junctions_for(r, roads, tree, stats):
    """Same-level crossing buffers; accept shared points and real near-endpoint side streets."""
    found = []
    query = tree.query(r.geom, predicate="dwithin", distance=2.)
    for j in query:
        o = roads[j]
        if o is r or o.rid == r.rid:
            continue
        if o.cls not in CROSS_CLASSES:
            continue
        pairs = [(r.geom.project(p),o.geom.project(p)) for p in points_of(r.geom.intersection(o.geom))]
        if not pairs:
            # At a T some Overture centre lines stop short. Only test actual endpoints,
            # never continuously erase paint alongside another parallel carriageway.
            for x in (0.,o.s[-1]):
                p = Point(o.q[0 if x == 0. else -1])
                y = r.geom.project(p)
                if p.distance(r.geom) <= 2.:
                    pairs.append((y,x))
        for a,b in pairs:
            if abs(np.interp(a,r.s,r.height)-np.interp(b,o.s,o.height)) > 1.7:
                continue
            dr, do = r.tangent(a), o.tangent(b)
            norm = np.linalg.norm(dr)*np.linalg.norm(do)
            if norm < 1.e-6:
                continue
            sine = abs(float(dr[0]*do[1]-dr[1]*do[0]))/norm
            if sine < .32:  # parallel carriageways or a piece of the same route
                continue
            half = min(17., o.width/2 / max(.56,sine)+2.2)
            found.append((max(0.,a-half),min(r.s[-1],a+half)))
    stats["junction_gaps"] += len(merge_intervals(found))
    return merge_intervals(found)


def unit_point(p, row, u, v):
    """Point on the exact build_roads diagonal L0->R1 (u across, v along)."""
    l0,l1,r0,r1=p[row]
    if v>=u:
        return (1.-v)*l0+(v-u)*l1+u*r1
    return (1.-u)*l0+v*r1+(u-v)*r0


def clip_diagonal(poly, sign):
    out=[]
    prev=poly[-1]
    d=(prev[1]-prev[0])*sign
    for cur in poly:
        e=(cur[1]-cur[0])*sign
        if (d>=0.) != (e>=0.):
            t=d/(d-e)
            out.append((prev[0]+t*(cur[0]-prev[0]),prev[1]+t*(cur[1]-prev[1])))
        if e>=0.:
            out.append(cur)
        prev,d=cur,e
    return out


class Mesh:
    def __init__(self):
        self.parts=defaultdict(lambda:([],[],{}))
        self.stats=Counter()

    def strip(self,r, start,end,offset,width,style):
        if end-start < .42:
            return
        assert abs(offset) + width*.5 < r.width*.5
        a=.5+(offset-width/2)/r.width
        b=.5+(offset+width/2)/r.width
        first=max(0,int(np.searchsorted(r.s,start,side="right"))-1)
        last=min(len(r.s)-1,int(np.searchsorted(r.s,end)))
        for k in range(first,last):
            step=r.s[k+1]-r.s[k]
            if step<.0001:
                continue
            low=(max(start,r.s[k])-r.s[k])/step
            high=(min(end,r.s[k+1])-r.s[k])/step
            if high-low<=1.e-7:
                continue
            # Clip to both old surface triangles, rather than forming an independent road plane.
            rect=[(a,low),(b,low),(b,high),(a,high)]
            for sign in (-1,1):
                poly=clip_diagonal(rect,sign)
                if len(poly)<3:
                    continue
                pts=np.array([unit_point(r.corners,k,u,v) for u,v in poly])
                pts[:,2]+=LIFT
                mid=np.mean(pts,axis=0)
                tile=(math.floor(mid[0]/TILE),math.floor(-mid[1]/TILE))
                p=bg.to_ue(pts)
                vs,ids,keys=self.parts[tile]
                for i in range(1,len(pts)-1):
                    face=[p[x] for x in (0,i,i+1)]
                    d1,d2=face[1]-face[0],face[2]-face[0]
                    signed=d1[0]*d2[1]-d1[1]*d2[0]
                    if abs(signed) < .02:
                        continue
                    if signed>0.:
                        face[1],face[2]=face[2],face[1]
                    for point in face:
                        key=tuple(float(round(x,3)) for x in point)
                        if key not in keys:
                            keys[key]=len(vs)
                            vs.append(point)
                        ids.append(keys[key])
        self.stats[style]+=1

    def write(self,path):
        path=Path(path)
        path.parent.mkdir(parents=True,exist_ok=True)
        tmp=path.with_suffix(".part")
        parts={key:payload for key,payload in self.parts.items() if payload[1]}
        tri=0
        with tmp.open("wb") as f:
            f.write(struct.pack("<4s5I",b"MFRM",1,len(parts),self.stats["dash"],self.stats["solid"],self.stats["roads"]))
            for (x,y),(v,ix,_) in sorted(parts.items()):
                f.write(struct.pack("<iiII",x,y,len(v),len(ix)))
                f.write(np.asarray(v,dtype="<f4").tobytes())
                f.write(np.asarray(ix,dtype="<u4").tobytes())
                tri+=len(ix)//3
        os.replace(tmp,path)
        print(f"{self.stats['roads']} qualifying ribbons, {self.stats['dash']} dashes, "
              f"{self.stats['solid']} solid intervals, {self.stats['junction_gaps']} same-level intersection gaps, "
              f"{len(parts)} tiles, {tri} triangles, {path.stat().st_size} bytes",flush=True)


def build(cache,out):
    cache=Path(cache)
    table=pq.read_table(cache/"roads.parquet")
    ruleset=pq.read_table(cache/"road_rules.parquet").to_pylist()
    rules={r["id"]:(r["subclass"],car_rules(r["access_restrictions"],r["speed_limits"])[:2]) for r in ruleset}
    w=pq.read_table(cache/"water.parquet")
    extent=box(-bg.CITY_HALF,-bg.CITY_HALF,bg.CITY_HALF,bg.CITY_HALF)
    waters=[]
    for g,st in zip(shapely.from_wkb(w["geometry"].to_pylist()),w["subtype"].to_pylist()):
        if st not in ("river","water","reservoir","canal","lake","pond"):
            continue
        for p in bg.polygons_of(g):
            clipped=bg.project_geom(p).buffer(0).intersection(extent)
            seq=clipped.geoms if clipped.geom_type=="GeometryCollection" else [clipped]
            waters.extend(q for q in seq if q.area > 20.)
    ter=bg.Terrain(str(cache/"dem_N45E005.tif"),waters)
    bg.Z0=ter.z0
    ribbons=[]
    def visit(rid,cl,width,q,s,bridge,left,right,h):
        if cl not in CROSS_CLASSES:
            return
        s=s-s[0]
        if s[-1] > .3:
            r=Ribbon(rid,cl,width,q,s,bridge,left,right,h,LineString(q))
            l=np.c_[left,h]; p=np.c_[right,h]
            r.corners=np.stack([l[:-1],l[1:],p[:-1],p[1:]],axis=1)
            ribbons.append(r)
    bg.build_roads(None,ter,table,[],[],on_ribbon=visit)
    tree=shapely.STRtree([r.geom for r in ribbons])
    mesh=Mesh()
    for r in ribbons:
        subclass,(fwd,bwd)=rules.get(r.rid,(None,(False,False)))
        if not (fwd or bwd) or subclass in {"link","roundabout","traffic_circle","ramp"}:
            continue
        centre=r.cls in CENTRE_CLASSES and fwd and bwd and r.s[-1]>=MIN_CENTRE
        edge=r.cls in EDGE_CLASSES and r.s[-1]>=MIN_EDGE
        if not (centre or edge):
            continue
        avoid=junctions_for(r,ribbons,tree,mesh.stats)
        length=r.s[-1]
        blocks=merge_intervals(avoid+[(0.,GAP_NEAR_END),(max(0.,length-GAP_NEAR_END),length)])
        free=[(a[1],b[0]) for a,b in zip(blocks,blocks[1:]) if b[0]-a[1]>.8]
        if not free:
            continue
        mesh.stats["roads"]+=1
        for a,b in free:
            if edge:
                for offset in (-r.width/2+.60,r.width/2-.60):
                    mesh.strip(r,a,b,offset,.18,"solid")
            if centre:
                # A short warning line before longer avenues enter a real crossing.
                # Preserve the larger no-paint opening already cut out of that crossing.
                approach=6. if b-a>35. and r.width>=12. else 0.
                left=approach if any(abs(a-y)<.02 for x,y in avoid) else 0.
                right=approach if any(abs(b-x)<.02 for x,y in avoid) else 0.
                assert not any(a<y-1.e-7 and b>x+1.e-7 for x,y in avoid)
                if left: mesh.strip(r,a,a+left,0.,.17,"solid")
                if right: mesh.strip(r,b-right,b,0.,.17,"solid")
                start,end=a+left,b-right
                paint,gap=(3.,5.) if r.width>=12. else (2.1,4.4)
                stride=paint+gap
                for k in range(math.floor(start/stride),math.ceil(end/stride)):
                    x,y=max(start,k*stride),min(end,k*stride+paint)
                    mesh.strip(r,x,y,0.,.17,"dash")
    mesh.write(out)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cache",type=Path,default=Path(__file__).with_name("cache"))
    p.add_argument("--out",type=Path,required=True)
    a=p.parse_args()
    build(a.cache,a.out)
