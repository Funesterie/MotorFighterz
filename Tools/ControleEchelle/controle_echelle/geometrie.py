"""Calculs géométriques purs (numpy seul, sans Blender)."""
import numpy as np

SEUIL_NAPPE = 0.6          # part de l'aire projetée au-delà de laquelle un îlot ouvert est une nappe
SEUIL_VOLUME_FERME = 1e-6  # |volume| / aire^1.5 sous lequel un îlot fermé est considéré plat
SEUIL_VOLUME_OUVERT = 5e-3 # idem pour un îlot ouvert refermé artificiellement
SOUDURE = 1e-4             # mètres : sommets confondus


def etiqueter(n, a, b):
    """Composantes connexes de n sommets reliés par les arêtes (a, b)."""
    lab = np.arange(n)
    while True:
        la, lb = lab[a], lab[b]
        diff = la != lb
        if not diff.any():
            return lab
        la, lb = la[diff], lb[diff]
        np.minimum.at(lab, np.maximum(la, lb), np.minimum(la, lb))
        while True:
            saut = lab[lab]
            if np.array_equal(saut, lab):
                break
            lab = saut


def _analyser(P, T, soude):
    """Un dictionnaire par îlot de triangles ; 'tri' donne les indices de ses triangles."""
    bons = (T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2])
    origine = np.flatnonzero(bons)
    T = T[bons]
    if not len(T):
        return []
    n = len(P)
    lab = etiqueter(n, np.concatenate([T[:, 0], T[:, 1]]), np.concatenate([T[:, 1], T[:, 2]]))
    _, ilot = np.unique(lab[T[:, 0]], return_inverse=True)
    ilot = ilot.reshape(-1)
    k = int(ilot.max()) + 1

    # Arêtes orientées : deux faces voisines cohérentes parcourent leur arête commune en sens opposés.
    a = T.T.reshape(-1)
    b = T[:, [1, 2, 0]].T.reshape(-1)
    il_ar = np.tile(ilot, 3)
    cle = np.minimum(a, b).astype(np.int64) * n + np.maximum(a, b)
    _, premier, inv, nb = np.unique(cle, return_index=True, return_inverse=True, return_counts=True)
    inv = inv.reshape(-1)
    somme = np.bincount(inv, weights=np.where(a < b, 1.0, -1.0))
    il_u = il_ar[premier]
    incoherentes = np.bincount(il_u[(nb == 2) & (somme != 0)], minlength=k)
    non_fermees = np.bincount(il_u[(nb == 1) | ((nb > 2) & (somme != 0))], minlength=k)

    p0, p1, p2 = P[T[:, 0]], P[T[:, 1]], P[T[:, 2]]
    milieu = (p0 + p1 + p2) / 3
    nb_tri = np.bincount(ilot, minlength=k)
    centre = np.stack([np.bincount(ilot, milieu[:, i], k) for i in range(3)], 1) / nb_tri[:, None]
    c = centre[ilot]
    normale = np.cross(p1 - p0, p2 - p0) / 2
    aire = np.bincount(ilot, np.linalg.norm(normale, axis=1), k)
    aire_z = np.bincount(ilot, normale[:, 2], k)
    volume = np.bincount(ilot, np.einsum("ij,ij->i", p0 - c, np.cross(p1 - c, p2 - c)) / 6, k)

    # Trous refermés par un éventail autour du centre de chaque bord.
    bord = nb[inv] == 1
    zbord = np.full(k, np.nan)
    if bord.any():
        ba, bb, bi = a[bord], b[bord], il_ar[bord]
        _, boucle = np.unique(etiqueter(n, ba, bb)[ba], return_inverse=True)
        boucle = boucle.reshape(-1)
        m = np.bincount(boucle)
        g = (np.stack([np.bincount(boucle, P[ba, i]) for i in range(3)], 1) / m[:, None])[boucle]
        cb = centre[bi]
        volume += np.bincount(bi, np.einsum("ij,ij->i", g - cb, np.cross(P[bb] - cb, P[ba] - cb)) / 6, k)
        compte = np.bincount(bi, minlength=k)
        with np.errstate(invalid="ignore", divide="ignore"):
            zbord = np.bincount(bi, P[ba, 2], k) / compte

    zt = P[T][:, :, 2]
    zmin, zmax = np.full(k, np.inf), np.full(k, -np.inf)
    np.minimum.at(zmin, ilot, zt.min(1))
    np.maximum.at(zmax, ilot, zt.max(1))

    ordre = np.argsort(ilot, kind="stable")
    paquets = np.split(origine[ordre], np.cumsum(nb_tri)[:-1])
    res = []
    for i in range(k):
        A = aire[i]
        compacite = volume[i] / A ** 1.5 if A > 0 else 0.0
        if A <= 0:
            etat = "indetermine"
        elif incoherentes[i]:
            etat = "incoherent"
        elif not non_fermees[i]:
            etat = ("indetermine" if abs(compacite) <= SEUIL_VOLUME_FERME
                    else "ok" if compacite > 0 else "inverse")
        elif abs(aire_z[i]) / A > SEUIL_NAPPE:
            etat = "ok" if aire_z[i] > 0 else "nappe_vers_le_bas"
        elif (abs(compacite) > SEUIL_VOLUME_OUVERT
              and zbord[i] <= zmin[i] + (zmax[i] - zmin[i]) / 3):
            # Volume ouvert par le dessous : un bâtiment sans plancher.
            etat = "ok" if compacite > 0 else "probablement_inverse"
        else:
            etat = "indetermine"
        res.append({"etat": etat, "ferme": not non_fermees[i], "soude": soude, "tri": paquets[i],
                    "aretes_incoherentes": int(incoherentes[i]), "centre": centre[i], "aire": float(A)})
    return res


def orientation(P, T):
    """Oriente chaque îlot. Les îlots ouverts sont réexaminés après soudure des sommets confondus."""
    P = np.asarray(P, float)
    T = np.asarray(T, np.int64).reshape(-1, 3)
    bruts = _analyser(P, T, False)
    garder = [i for i in bruts if i["ferme"] or i["etat"] == "incoherent"]
    ouverts = [i["tri"] for i in bruts if not (i["ferme"] or i["etat"] == "incoherent")]
    if ouverts:
        T2 = T[np.concatenate(ouverts)]
        utiles, T2 = np.unique(T2, return_inverse=True)
        Q = P[utiles]
        _, prem, inv = np.unique(np.round(Q / SOUDURE).astype(np.int64), axis=0,
                                 return_index=True, return_inverse=True)
        garder += _analyser(Q[prem], inv.reshape(-1)[T2.reshape(-1)].reshape(-1, 3), True)
    return garder


def enveloppe(xy):
    """Enveloppe convexe 2D (chaîne monotone d'Andrew)."""
    pts = np.unique(np.asarray(xy, float), axis=0)
    if len(pts) < 3:
        return pts
    liste = pts.tolist()

    def moitie(suite):
        h = []
        for p in suite:
            while len(h) > 1 and ((h[-1][0] - h[-2][0]) * (p[1] - h[-2][1])
                                  - (h[-1][1] - h[-2][1]) * (p[0] - h[-2][0])) <= 0:
                h.pop()
            h.append(p)
        return h[:-1]
    return np.array(moitie(liste) + moitie(liste[::-1]))


def rectangle(xy):
    """(longueur, largeur) du plus petit rectangle horizontal orienté contenant les points."""
    h = enveloppe(xy)
    if len(h) == 1:
        return 0.0, 0.0
    meilleur = None
    for d in np.roll(h, -1, axis=0) - h:
        d = d / np.linalg.norm(d)
        u, v = h @ d, h @ np.array([-d[1], d[0]])
        a, b = float(np.ptp(u)), float(np.ptp(v))
        if meilleur is None or a * b < meilleur[0]:
            meilleur = (a * b, max(a, b), min(a, b))
    return meilleur[1], meilleur[2]


def diametre(xy):
    """Plus grande distance horizontale entre deux points."""
    h = enveloppe(xy)
    return max(float(np.linalg.norm(h - p, axis=1).max()) for p in h)
