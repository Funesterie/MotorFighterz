#!/usr/bin/env python3
"""Contrôle du lot témoin Blender -> Unreal (Python 3 standard, sans dépendance).
  python controle_temoin.py reference            écrit temoin_reference.json
  python controle_temoin.py autotest             vérifie le contrôleur sur des mesures simulées
  python controle_temoin.py verifier FICHIER     compare une mesure Unreal ; code retour 0 = conforme
Blender : mètres, X=Est, Y=Nord, Z=Haut. Unreal : cm, X=Est, Y=Sud, Z=Haut."""
import copy, itertools, json, math, os, sys

TOL_SOMMET = 0.01   # cm, par axe
TOL_NORMALE = 1.0   # degrés
TOL_TRACE = 0.5     # cm
TOL_ACTEUR = 1e-4   # cm, degrés ou facteur
FACES = [(0,3,2,1), (4,5,6,7), (0,1,5,4), (1,2,6,5), (2,3,7,6), (3,0,4,7)]

def boite(e0, e1, n0, n1, z0, haut):
    c = [(e0,n0), (e1,n0), (e1,n1), (e0,n1)]
    h = haut if callable(haut) else (lambda e, n: haut)
    return [[e,n,z0] for e,n in c] + [[e,n,round(h(e,n),6)] for e,n in c]

SOLIDES = {
    "dalle":    boite(-10, 70, -5, 55, -0.5, 0.0),
    "bordure":  boite(0, 30, 5, 5.3, 0.0, 0.14),
    "batiment": boite(10, 22, 30, 38, 0.0, 9.0),
    "rampe":    boite(40, 60, 10, 16, 0.0, lambda e,n: 0.2 + 0.10*(e-40) + 0.05*(n-10)),
}
ANCRES = {"A": [0,5,0.14], "B": [60,16,2.5], "C": [10,38,9], "D": [-10,-5,0]}

def conv(p): return [100*p[0], -100*p[1], 100*p[2]]
def nconv(n): return [n[0], -n[1], n[2]]
def sub(a, b): return [x-y for x,y in zip(a,b)]
def dot(a, b): return sum(x*y for x,y in zip(a,b))
def cross(a, b): return [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]]
def unit(a):
    l = math.sqrt(dot(a,a))
    return [x/l for x in a] if l else [0,0,0]
def angle(a, b): return math.degrees(math.acos(max(-1, min(1, dot(unit(a), unit(b))))))
def nface(v, f): return unit(cross(sub(v[f[1]],v[f[0]]), sub(v[f[2]],v[f[0]])))

SOMMETS = [p for v in SOLIDES.values() for p in v]
FACES_G = [(frozenset(8*i+k for k in f), nface(v,f))
           for i,v in enumerate(SOLIDES.values()) for f in FACES]
NR = unit([-0.10, -0.05, 1])
# id: départ (cm), arrivée (cm), impact attendu (cm) ou None, normale attendue
TRACES = {
    "T1_dalle":        ([500,-2000,2000],  [500,-2000,-2000],  [500,-2000,0],     [0,0,1]),
    "T2_toit":         ([1600,-3400,2000], [1600,-3400,-2000], [1600,-3400,900],  [0,0,1]),
    "T3_rampe":        ([5000,-1300,2000], [5000,-1300,-2000], [5000,-1300,135],  nconv(NR)),
    "T4_bordure":      ([1500,-515,2000],  [1500,-515,-2000],  [1500,-515,14],    [0,0,1]),
    "T5_entre_hulls":  ([3500,-2000,2000], [3500,-2000,-2000], [3500,-2000,0],    [0,0,1]),
    "T6_mur_ouest":    ([0,-3400,450],     [4000,-3400,450],   [1000,-3400,450],  [-1,0,0]),
    "T7_mur_sud":      ([1600,0,450],      [1600,-5000,450],   [1600,-3000,450],  [0,1,0]),
    "T8_vide_miroir":  ([500,2000,2000],   [500,2000,-2000],   None,              None),
}

def reference():
    return {"unites": "blender_m en metres (E,N,H) ; unreal_cm en cm (E,S,H)",
        "solides_blender_m": SOLIDES, "faces": FACES,
        "ancres": {k: {"blender_m": p, "unreal_cm": conv(p)} for k,p in ANCRES.items()},
        "traces_unreal": {k: {"depart": a, "arrivee": b, "impact": c, "normale": n}
                          for k,(a,b,c,n) in TRACES.items()}}

def candidats():
    for k in (100, 1, 10000, 0.01):
        for perm in itertools.permutations(range(3)):
            for s in itertools.product((1,-1), repeat=3):
                yield k, perm, s

def appliquer(k, perm, s, p): return [k*s[i]*p[perm[i]] for i in range(3)]

def apparier(mesures, attendus, tol):
    idx = []
    for m in mesures:
        j = min(range(len(attendus)), key=lambda q: max(abs(x-y) for x,y in zip(m, attendus[q])))
        if max(abs(x-y) for x,y in zip(m, attendus[j])) > tol: return None
        idx.append(j)
    return idx if len(set(idx)) == len(attendus) else None

def diagnostic(k, perm, s):
    d = []
    if k != 100: d.append("échelle x%g par rapport à l'attendu" % (k/100))
    if (perm, s) != ((0,1,2), (1,-1,1)):
        inv = sum(perm[i] > perm[j] for i in range(3) for j in range(i+1,3))
        det = (-1)**inv * s[0]*s[1]*s[2]
        # la conversion correcte inverse la chiralité une fois : det = -1
        if perm == (0,1,2) and s == (1,1,1): d.append("inversion de Y absente ou appliquée deux fois (miroir)")
        elif det > 0: d.append("miroir combiné à une permutation d'axes")
        elif perm[2] == 2 and s[2] == 1: d.append("rotation parasite autour de la verticale (option d'axe avant)")
        else: d.append("axe vertical mal converti (rotation parasite)")
    return " ; ".join(d)

def verifier(m):
    r = []
    def note(nom, ok, detail=""): r.append((nom, bool(ok), detail))
    V = m["vertices"]
    if not V: return [("Sommets", False, "aucun sommet mesuré")]
    idx = apparier(V, [conv(p) for p in SOMMETS], TOL_SOMMET)
    if idx: note("Sommets, axes et échelle", True, "32 positions retrouvées à %g cm" % TOL_SOMMET)
    else:
        c = next((c for c in candidats()
                  if apparier(V, [appliquer(*c, p) for p in SOMMETS], TOL_SOMMET*max(1, c[0]/100))), None)
        note("Sommets, axes et échelle", False, diagnostic(*c) if c else
             "aucune conversion simple reconnue ; géométrie ou origine modifiée")
    if idx:
        T, N, pire, signes, faux, faces = m["triangles"], m["normals"], 0, set(), 0, {}
        for t in range(0, len(T), 3):
            tri = T[t:t+3]
            f = [(q,n) for q,(q_set,n) in enumerate(FACES_G) if {idx[i] for i in tri} <= q_set]
            if len(f) != 1: faux += 1; continue
            faces[f[0][0]] = faces.get(f[0][0], 0) + 1
            pire = max([pire] + [angle(N[i], nconv(f[0][1])) for i in tri])
            g = cross(sub(V[tri[1]],V[tri[0]]), sub(V[tri[2]],V[tri[0]]))
            signes.add(dot(g, nconv(f[0][1])) > 0)
        note("Triangles", faux == 0 and len(faces) == 24 and set(faces.values()) == {2},
             "%d triangles, %d hors face" % (len(T)//3, faux))
        note("Normales", pire <= TOL_NORMALE, "écart maximal %.3f°" % pire)
        note("Enroulement homogène", len(signes) == 1)
    a = m["acteur"]
    ec = max([abs(x) for x in a["location"]+a["rotation"]] + [abs(x-1) for x in a["scale"]])
    note("Acteur neutre (0 ; 0 ; 1)", ec <= TOL_ACTEUR, str(a))
    note("Build Scale = 1", max(abs(x-1) for x in m["build_scale"]) <= TOL_ACTEUR, str(m["build_scale"]))
    note("Quatre coques convexes", m["convexes"] == 4, "mesuré : %s" % m["convexes"])
    for mode in ("simple", "complexe"):
        for k,(_,_,p,n) in TRACES.items():
            h = m["traces"][mode].get(k, "absent")
            if h == "absent": note("%s %s" % (k,mode), False, "non mesuré"); continue
            if p is None or h is None:
                note("%s %s" % (k,mode), p is None and h is None, "impact" if h else "aucun impact"); continue
            d = math.dist(h["point"], p); an = angle(h["normal"], n)
            note("%s %s" % (k,mode), d <= TOL_TRACE and an <= TOL_NORMALE, "%.3f cm, %.3f°" % (d,an))
    return r

def simuler(f=conv, fn=nconv):
    V, T, N = [], [], []
    for v in SOLIDES.values():
        for q in FACES:
            b = len(V); n = nface(v,q)
            V += [f(v[i]) for i in q]; N += [fn(n)]*4; T += [b,b+2,b+1, b,b+3,b+2]
    tr = {k: None if p is None else {"point": p, "normal": n} for k,(_,_,p,n) in TRACES.items()}
    return {"vertices": V, "triangles": T, "normals": N,
            "acteur": {"location": [0,0,0], "rotation": [0,0,0], "scale": [1,1,1]},
            "build_scale": [1,1,1], "convexes": 4, "traces": {"simple": tr, "complexe": copy.deepcopy(tr)}}

def autotest():
    def ko(m): return [(a,c) for a,b,c in verifier(m) if not b]
    cas = [("conforme", simuler(), None)]
    for nom, f, mot in [
        ("échelle appliquée deux fois", lambda p: [100*x for x in conv(p)], "x100"),
        ("échelle jamais appliquée", lambda p: [x/100 for x in conv(p)], "x0.01"),
        ("Y inversé deux fois", lambda p: [100*p[0], 100*p[1], 100*p[2]], "miroir"),
        ("rotation de 90°", lambda p: [100*p[1], 100*p[0], 100*p[2]], "axe avant"),
        ("Y vertical non converti", lambda p: [100*p[0], 100*p[2], 100*p[1]], "vertical"),
        ("décalage de 1 cm", lambda p: [conv(p)[0]+1]+conv(p)[1:], "aucune conversion")]:
        cas.append((nom, simuler(f), mot))
    m = simuler(fn=lambda n: [-x for x in nconv(n)]); cas.append(("normales inversées", m, "180"))
    m = simuler(fn=lambda n: n); cas.append(("normales sans inversion de Y", m, "180"))
    m = simuler(); m["acteur"]["scale"] = [100]*3; cas.append(("échelle 100 cachée dans l'acteur", m, "100"))
    m = simuler(); m["convexes"] = 1; cas.append(("une seule coque", m, "mesuré : 1"))
    m = simuler(); m["traces"]["simple"]["T8_vide_miroir"] = {"point": [500,2000,0], "normal": [0,0,1]}
    cas.append(("collision en miroir", m, "impact"))
    # Arrondis : positions en float32 et normales sur 8 bits signés
    import struct
    m = simuler(); m["vertices"] = [list(struct.unpack("3f", struct.pack("3f", *v))) for v in m["vertices"]]
    m["normals"] = [[round(x*127)/127 for x in n] for n in m["normals"]]; cas.append(("arrondis réalistes", m, None))
    bon = True
    for nom, m, mot in cas:
        e = ko(m); ok = (not e) if mot is None else any(mot in str(c) for _,c in e)
        bon &= ok; print("OK " if ok else "KO ", nom, "->", e[0] if e else "accepté")
    # Unicité : aucune des 192 conversions candidates ne se confond avec une autre
    ref = [[appliquer(*c,p) for p in SOMMETS] for c in candidats()]
    col = sum(1 for i in range(48) for j in range(48) if i != j and apparier(ref[i], ref[j], 1.0))
    print("OK " if not col else "KO ", "48 orientations distinctes à 1 cm près")
    return bon and not col

if __name__ == "__main__":
    a = sys.argv[1:] or [""]
    if a[0] == "reference":
        p = os.path.join(os.path.dirname(os.path.abspath(__file__)), "temoin_reference.json")
        with open(p, "w", encoding="utf-8") as h: json.dump(reference(), h, indent=1, ensure_ascii=False)
        print(p)
    elif a[0] == "autotest": sys.exit(0 if autotest() else 1)
    elif a[0] == "verifier" and len(a) == 2:
        with open(a[1], encoding="utf-8") as h: res = verifier(json.load(h))
        for n,ok,d in res: print("OK " if ok else "KO ", n, "|", d)
        ok = all(x[1] for x in res); print("RÉSULTAT :", "CONFORME" if ok else "NON CONFORME"); sys.exit(0 if ok else 1)
    else: print(__doc__); sys.exit(2)
