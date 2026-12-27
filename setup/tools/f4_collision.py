#!/usr/bin/env python3
"""f4_collision.py DATA NV_DATA [--out DIR] [--cache DIR] [--only EDID,...] [--jobs N] [--log OUT.tsv]
Each converted piece's collision made from Fallout 4's own (24 Dec; the creator: "that we ported over the meshes and
items correctly"). The converter boxed the drawn mesh in voxels: curved roofs came out as steps, walls stood up to 60
units proud, and a stair was a wedge solid down to the ground. Fallout 4's nifs hold the shapes its own player walks on
(f4_havok.py reads them), so those are used, as convex shapes, the kind New Vegas's Havok already takes from the converter:

  - a convex polytope, capsule or sphere is one hull;
  - a triangle mesh is cut into its connected parts; a closed convex part is one hull; the rest is cut into flat convex
    patches (_patches), a patch with its opposite face close behind it becomes one solid board (_boards), and what is
    left a sheet SHEET thick, behind its face;
  - Fallout 4's stair helpers (its layer 31: the 45-degree ramp its characters climb) are solid too: New Vegas has no
    layer for characters only (APPROX(stair-ramp): a bullet stops at the ramp, not at the tread under it). A stair without one
    (Shack Stairs 01) gets a slab over its treads, 45 degrees at most, the steepest New Vegas's player climbs;
  - the layers that stop nobody there (triggers, NAVCUT, line of sight) are left out.

The body, layer 2, radius and material are the converter's. Its several collision objects (a doorway isn't filled as one
navmesh obstacle: convert_all.nav_groups) are made again for the new shapes. A door's leaf keeps its body, on its node.
A piece Fallout 4 gives no solid collision, and one on New Vegas's own mesh, stay as they are.

Runs after the converter (firstrun/build.py: collision), before the materials, dropproxy and boxes steps, which read the
meshes. Idempotent: it works from Fallout 4's file every time. --out writes the changed meshes to another folder and
leaves DATA alone. F4DATA (environment) is Fallout 4's Data.
"""
import argparse
import os
import sys
import tempfile
import traceback
from collections import Counter
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import crew  # noqa: E402
import f4_havok  # noqa: E402
import f4_piece  # noqa: E402

HAVOK = 7.0
RADIUS = 0.7     # the shapes' convex radius: their surface stands this far out of their corners
SHEET = 3.0      # a lone sheet's thickness, behind its face
BOARD = 40.0     # two faces back to back at most this far apart are one solid
SOLID = {1, 2, 3, 4, 9, 10, 26, 27, 28, 29}
STAIR = 31
MAXV = 60        # corners in one hull
FLAT = 1.0       # a patch's corners off its plane at most
LIST = 200       # shapes in one list


def hull(P):
    """(corners, planes (n, 4)) of a convex hull in game units, or None when flat"""
    from scipy.spatial import ConvexHull, QhullError
    try:
        h = ConvexHull(P)
    except (QhullError, ValueError):
        return None
    if h.volume < 0.5:
        return None
    V = P[h.vertices]
    if len(V) > MAXV:  # a finely round shape: the corners furthest out in evenly spread directions
        k = np.arange(MAXV) + 0.5
        phi, th = np.arccos(1 - 2 * k / MAXV), np.pi * (1 + 5 ** 0.5) * k
        D = np.c_[np.cos(th) * np.sin(phi), np.sin(th) * np.sin(phi), np.cos(phi)]
        V = V[np.unique((V @ D.T).argmax(0))]
        h = ConvexHull(V)
    return V, np.unique(h.equations.round(5), axis=0)


def grown(V, d):
    """V's hull moved out by d (in, for d < 0) along each axis about its middle, never past half its own thickness"""
    lo, hi = V.min(0), V.max(0)
    half = np.maximum((hi - lo) / 2, 1e-3)
    want = np.maximum(half + d, np.minimum(half, 0.5))
    return (V - (lo + hi) / 2) * (want / half) + (lo + hi) / 2


def primitive(s):
    V, r = np.asarray(s["V"], float), float(np.max(s["r"])) if np.size(s["r"]) else 0.0
    if s["kind"] in ("capsule", "sphere") or len(np.unique(V.round(3), axis=0)) < 3:
        a = np.pi / 4 * np.arange(8)
        b = np.array([-np.pi / 2, -np.pi / 4, 0, np.pi / 4, np.pi / 2])
        q = np.array([(np.cos(t) * np.cos(x), np.sin(t) * np.cos(x), np.sin(x)) for t in a for x in b])
        ax = V[-1] - V[0]
        if np.linalg.norm(ax) > 1e-6:  # the ball's pole along the capsule
            z = ax / np.linalg.norm(ax)
            x = np.cross(z, [1, 0, 0] if abs(z[0]) < .8 else [0, 1, 0])
            x /= np.linalg.norm(x)
            q = q @ np.array([x, np.cross(z, x), z])
        q = q * max(r - RADIUS, 0.3)
        return np.vstack([v + q for v in V])
    return grown(V, r - RADIUS) if abs(r - RADIUS) > 0.05 else V


# ---- a triangle mesh into convex parts
def _weld(T):
    """(points, triangles) with corners closer than 0.1 joined, the empty triangles dropped"""
    P, inv = np.unique((T.reshape(-1, 3) / 0.1).round().astype(np.int64), axis=0, return_inverse=True)
    I = inv.reshape(-1, 3)
    V = P * 0.1
    I = I[(I[:, 0] != I[:, 1]) & (I[:, 1] != I[:, 2]) & (I[:, 2] != I[:, 0])]
    ar = np.linalg.norm(np.cross(V[I[:, 1]] - V[I[:, 0]], V[I[:, 2]] - V[I[:, 0]]), axis=1) / 2
    I = I[ar > 0.02]
    return V, I


def _parts(V, I):
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    e = np.vstack([I[:, [0, 1]], I[:, [1, 2]]])
    n, lab = connected_components(coo_matrix((np.ones(len(e)), (e[:, 0], e[:, 1])), (len(V), len(V))), directed=False)
    who = lab[I[:, 0]]
    return [I[who == k] for k in np.unique(who)]


def _convex_part(V, I):
    """the part's corners when it is a closed convex body (an open underneath allowed), else None"""
    from scipy.spatial import ConvexHull, QhullError
    P = V[np.unique(I)]
    if len(P) < 4 or np.sort(np.ptp(P, axis=0))[0] < 0.2:
        return None
    try:
        h = ConvexHull(P)
    except QhullError:
        return None
    c = V[I].mean(1)
    if (h.equations[:, :3] @ c.T + h.equations[:, 3:]).max(0).min() < -1.0:
        return None
    A = lambda F: np.linalg.norm(np.cross(F[:, 1] - F[:, 0], F[:, 2] - F[:, 0]), axis=1) / 2  # noqa: E731
    F = P[h.simplices]
    under = h.equations[:, 2] < -0.7
    if A(V[I]).sum() < 0.97 * A(F)[~under].sum():
        return None
    return P


def _hull2(Q):
    """(area, corners) of 2D points' hull"""
    from scipy.spatial import ConvexHull, QhullError
    try:
        h = ConvexHull(Q)
        return h.volume, h.vertices
    except (QhullError, ValueError):
        return 0.0, np.arange(len(Q))


def _basis(n):
    x = np.cross(n, [0, 0, 1] if abs(n[2]) < 0.9 else [1, 0, 0])
    x /= np.linalg.norm(x)
    return np.array([x, np.cross(n, x)])


def _patches(V, I):
    """flat convex patches: neighbouring triangles joined while the patch stays flat (FLAT) and convex (2% over its own
    area, 6 square units at least). [dict(P corners, n, area)]"""
    N = np.cross(V[I[:, 1]] - V[I[:, 0]], V[I[:, 2]] - V[I[:, 0]])
    A = np.linalg.norm(N, axis=1) / 2
    N = N / (2 * A)[:, None]
    grp = [dict(v=set(map(int, t)), n=n, a=float(a)) for t, n, a in zip(I, N, A)]
    near = [set() for _ in grp]
    edge = {}
    for k, t in enumerate(I):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            e = tuple(sorted((int(t[a]), int(t[b]))))
            for j in edge.get(e, []):
                near[k].add(j)
                near[j].add(k)
            edge.setdefault(e, []).append(k)
    alive = set(range(len(grp)))
    todo = sorted(alive, key=lambda k: grp[k]["a"])

    def joined(a, b):
        ga, gb = grp[a], grp[b]
        if ga["n"] @ gb["n"] < 0.95:
            return None
        n = ga["n"] * ga["a"] + gb["n"] * gb["a"]
        n /= np.linalg.norm(n)
        vs = np.fromiter(ga["v"] | gb["v"], int)
        P = V[vs]
        d = P @ n
        if np.ptp(d) > 2 * FLAT:
            return None
        ar, hv = _hull2(P @ _basis(n).T)
        own = ga["a"] + gb["a"]
        if ar - own > max(0.02 * own, 6.0):
            return None
        return dict(v=set(map(int, vs[hv])), n=n, a=own), ar - own
    while todo:
        k = todo.pop(0)
        if k not in alive:
            continue
        best = None
        for j in near[k]:
            if j in alive and j != k:
                g = joined(k, j)
                if g and (best is None or g[1] < best[2]):
                    best = (j, g[0], g[1])
        if best is None:
            continue
        j, g, _x = best
        grp[k] = g
        alive.discard(j)
        near[k] = {x for x in near[k] | near[j] if x in alive and x != k}
        for x in near[k]:
            near[x].discard(j)
            near[x].add(k)
        todo.append(k)
    return [dict(P=V[np.fromiter(grp[k]["v"], int)], n=grp[k]["n"], a=grp[k]["a"]) for k in alive]


def _inside(P, eq, by):
    return (P @ eq[:, :3].T + eq[:, 3]).max(1) < -by


def _points(F, step=10.0):
    """points inside the triangles F (n, 3, 3), about step apart"""
    L = np.linalg.norm(F - np.roll(F, 1, axis=1), axis=2).max(1)
    n = np.clip(np.ceil(L / step), 1, 40).astype(int)
    out = []
    for k in np.unique(n):
        u, v = np.meshgrid(np.arange(k), np.arange(k))
        m = u + v < k
        u, v = ((u[m] + 1 / 3) / k)[None, :, None], ((v[m] + 1 / 3) / k)[None, :, None]
        A = F[n == k]
        out.append((A[:, None, 0] + u * (A[:, 1] - A[:, 0])[:, None] + v * (A[:, 2] - A[:, 0])[:, None]).reshape(-1, 3))
    return np.vstack(out)


def _boards(pa, S):
    """patches with their opposite face behind them, as solids; the patches a solid holds go. S: points on the mesh's
    surface: none may lie inside a solid. (solids' corners, the patches left)"""
    solids, eqs = [], []
    order = sorted(range(len(pa)), key=lambda k: -pa[k]["a"])
    used = set()
    for i in order:
        p = pa[i]
        if i in used or p["a"] < 40:
            continue
        B, best = _basis(p["n"]), None
        d0 = float((p["P"] @ p["n"]).mean())
        a0, _v = _hull2(p["P"] @ B.T)
        for j in order:
            q = pa[j]
            if j == i or q["n"] @ p["n"] > -0.95:
                continue
            gap = d0 - float((q["P"] @ p["n"]).mean())
            if not 0.2 < gap <= BOARD:
                continue
            a1, _v = _hull2(q["P"] @ B.T)
            both, _v = _hull2(np.vstack([p["P"], q["P"]]) @ B.T)
            if both > 1.35 * min(a0, a1) + 8:
                continue
            if best is None or gap < best[0]:
                best = (gap, j)
        if best is None:
            continue
        P = np.vstack([p["P"], pa[best[1]]["P"]])
        h = hull(P)
        if h is None or (len(S) and _inside(S, h[1], 1.5).any()):
            continue
        used |= {i, best[1]}
        solids.append(P)
        eqs.append(h[1])
    left = []
    for k, p in enumerate(pa):
        if k in used:
            continue
        c = p["P"].mean(0)
        q = np.vstack([p["P"], c, (p["P"] + c) / 2])
        if any(_inside(q, e, -1.5).all() for e in eqs):
            continue
        left.append(p)
    return solids, left


def mesh_hulls(T):
    """a triangle mesh (n, 3, 3) as convex corner sets"""
    out = []
    V, I = _weld(np.asarray(T, float))
    for J in _parts(V, I) if len(I) else []:
        P = _convex_part(V, J)
        if P is not None:
            out.append(grown(P, -RADIUS))
            continue
        pa = _patches(V, J)
        F = V[J]
        solids, left = _boards(pa, _points(F))
        out += [grown(P, -RADIUS) for P in solids]
        for p in left:
            wide = np.ptp(p["P"] @ _basis(p["n"]).T, axis=0)
            if p["a"] < 12 or (wide.min() < 2 and p["a"] < 100):  # an edge's rim: its neighbours hold it
                continue
            out.append(np.vstack([p["P"] - RADIUS * p["n"], p["P"] - (SHEET - RADIUS) * p["n"]]))
    return out


def _dedupe(H):
    """hulls whole inside another left out"""
    keep = []
    H = sorted(H, key=lambda h: -float(np.prod(np.ptp(h[0], axis=0) + 0.1)))
    for V, eq in H:
        if not any(_inside(V, e, -0.3).all() for _v, e in keep):
            keep.append((V, eq))
    return keep


# ---- stairs
def ramp(shapes, V, T, edid):
    """a slab over the treads of a stair Fallout 4 gives no helper, else None. Its top runs along the treads' front edges,
    45 degrees at most: past the foot when they are steeper"""
    import convert_all as ca
    if not any(w in edid.lower() for w in ca.STAIR_WORDS):
        return None
    st = ca.stair_layout(V, T)
    if st is None or st["n"] < ca.TREADS_MIN:
        return None
    ax, o, sign = st["ax"], 1 - st["ax"], st["sign"]
    run = (st["front"] - st["foot"]) * sign
    rise = st["z_top"] - st["z_bot"]
    first = rise / (st["n"] + 0.0) if st["n"] else 0  # one step's height, about
    slope = min(1.0, (rise - first) / max(run, 1.0))
    end = rise / slope
    pts = []
    for w in (st["w0"], st["w1"]):
        for r, z in ((end, 0.0), (0.0, rise), (0.0, rise - 10.0), (max(0.0, end - 10.0 / slope), 0.0)):
            p = [0.0, 0.0, 0.0]
            p[ax], p[o], p[2] = st["front"] - sign * r, w, st["z_bot"] + z - RADIUS
            pts.append(p)
    return np.array(pts)


def footed(P, foot):
    """a stair helper with its slope carried on down to the height `foot`, 8 under the piece's lowest point (a slope that
    starts at the very floor stopped the player too): Fallout 4's ends in an edge up to 10 high, which
    its characters step over and New Vegas's player stopped at (collision_test, Shack Stairs 02)"""
    from scipy.spatial import ConvexHull
    h = ConvexHull(P)
    up = (h.equations[:, 2] > 0.6) & (h.equations[:, 2] < 0.97)
    if not up.any():
        return P
    A = {}
    for e, a in zip(h.equations[up].round(4), _areas(P[h.simplices[up]])):
        A[tuple(e)] = A.get(tuple(e), 0.0) + a
    e = np.array(max(A, key=A.get))
    top = P[np.abs(P @ e[:3] + e[3]) < 0.1]
    edge = top[top[:, 2] < top[:, 2].min() + 1.0]
    drop = edge[:, 2].min() - foot
    if drop <= 0.5 or len(edge) < 2:
        return P
    xy = e[:2] / np.linalg.norm(e[:2])
    run = drop * e[2] / np.linalg.norm(e[:2])
    return np.vstack([P, edge + np.r_[xy * run, -drop]])


def _areas(F):
    return np.linalg.norm(np.cross(F[:, 1] - F[:, 0], F[:, 2] - F[:, 0]), axis=1) / 2


def piece_hulls(f4, edid=""):
    """[(corners, planes, node)] in model space, game units: a piece's collision"""
    out, stair = [], []
    cols = f4_havok.piece_collision(f4)
    foot = min([float((s["T"].reshape(-1, 3) if "T" in s else s["V"])[:, 2].min()) for s in cols if s["layer"] in SOLID and len(s.get("T", s.get("V")))] or [0.0])
    for s in cols:
        if s["layer"] in SOLID:
            ps = mesh_hulls(s["T"]) if "T" in s else [primitive(s)]
        elif s["layer"] == STAIR:
            P = np.asarray(s["T"], float).reshape(-1, 3) if "T" in s else np.asarray(s["V"], float)
            ps = [footed(P, foot - 8.0)] if "V" in s else mesh_hulls(s["T"])
            stair.append(P)
        else:
            continue
        out += [(P, s["node"]) for P in ps]
    if out and not stair:
        ss = [s for s in f4["shapes"] if s["V"] is not None and len(s["T"]) and not s["hidden"] and (s["mat"] or any(s["tex"]))
              and not s["name"].startswith("EditorMarker")]
        if ss:
            off = np.cumsum([0] + [len(s["V"]) for s in ss[:-1]])
            P = ramp(out, np.vstack([s["V"] for s in ss]).astype(float), np.vstack([s["T"] + o for s, o in zip(ss, off)]), edid)
            if P is not None:
                out.append((P, None))
    res = []
    for node in sorted({n for _p, n in out}, key=str):
        H = [h for h in (hull(P) for P, n in out if n == node) if h is not None]
        res += [(V, eq, node) for V, eq in _dedupe(H)]
    return res


# ---- into the nif
def list_shape(H, old):
    """a bhkListShape of the hulls (their body's space, game units) with old's material, radius and shape info"""
    from pyffi.formats.nif import NifFormat as N
    ls = N.bhkListShape()
    ls.material = old.material
    ls.num_sub_shapes = ls.num_unknown_ints = len(H)
    ls.sub_shapes.update_size()
    ls.unknown_ints.update_size()
    for i, (V, eq) in enumerate(H):
        sh = N.bhkConvexVerticesShape()
        sh.material, sh.radius = old.material, RADIUS / HAVOK
        for k in range(6):
            sh.unknown_6_floats[k] = old.unknown_6_floats[k]
        sh.num_vertices, sh.num_normals = len(V), len(eq)
        sh.vertices.update_size()
        sh.normals.update_size()
        for v, c in zip(sh.vertices, V / HAVOK):
            v.x, v.y, v.z, v.w = float(c[0]), float(c[1]), float(c[2]), 0.0
        for v, e in zip(sh.normals, eq):
            v.x, v.y, v.z, v.w = float(e[0]), float(e[1]), float(e[2]), float(e[3] / HAVOK)
        ls.sub_shapes[i] = sh
    return ls


def _filled(H, lo, n, cell):
    G = np.zeros(n, bool)
    for V, eq in H:
        a = np.clip(np.floor((V.min(0) - lo) / cell + 1e-6).astype(int), 0, n - 1)
        b = np.clip(np.ceil((V.max(0) - lo) / cell - 1e-6).astype(int), a + 1, n)
        g = np.stack(np.meshgrid(*[lo[k] + (np.arange(a[k], b[k]) + 0.5) * cell for k in range(3)], indexing="ij"), -1)
        # a cell the hull reaches: its middle within half a cell of it (thin sheets fill the cells they pass)
        G[a[0]:b[0], a[1]:b[1], a[2]:b[2]] |= (g @ eq[:, :3].T + eq[:, 3]).max(-1) <= cell * 0.5
    return G


def nav_groups(H):
    """convert_all.nav_groups for hulls: which hulls share a collision object, so that no object's bounding box takes in
    room an actor fits in. Lists of indices"""
    import convert_all as ca
    from scipy import ndimage
    B = np.array([np.r_[V.min(0), V.max(0)] for V, _e in H])
    if len(H) < 2 or B[:, 5].max() - B[:, 2].min() < 48.0:
        return [list(range(len(H)))]
    cell = ca.NAV_CELL
    lo, hi = B[:, :3].min(0), B[:, 3:].max(0)
    n = np.maximum(1, np.ceil((hi - lo) / cell).astype(int))
    full = _filled(H, lo, n, cell)
    need, keep = int(np.ceil(ca.NAV_HEIGHT / cell)), int(np.ceil(ca.NAV_KEEP / cell))
    space = np.zeros(n, bool)
    room = np.zeros(n, bool)
    for k in range(n[2]):
        room[:, :, k] = ndimage.distance_transform_edt(np.pad(~full[:, :, k], 1, constant_values=True))[1:-1, 1:-1] * cell >= ca.NAV_RADIUS
    for x, y in np.argwhere(room.any(2)):
        c = np.flatnonzero(np.diff(np.r_[0, room[x, y].astype(np.int8), 0]))
        for k, e in zip(c[::2], c[1::2]):
            if (e - k >= need or e == n[2]) and k * cell <= ca.NAV_FLOOR:
                space[x, y, k:min(e, k + keep)] = True
    I = np.zeros(n + 1, int)
    I[1:, 1:, 1:] = space.cumsum(0).cumsum(1).cumsum(2)

    def void(m):  # (.., 6) boxes: any of the room in them
        a = np.clip(np.floor((m[..., :3] - lo) / cell + 1e-6).astype(int), 0, n)
        b = np.clip(np.ceil((m[..., 3:] - lo) / cell - 1e-6).astype(int), 0, n)
        x0, y0, z0, x1, y1, z1 = *np.moveaxis(a, -1, 0), *np.moveaxis(b, -1, 0)
        return (I[x1, y1, z1] - I[x0, y1, z1] - I[x1, y0, z1] - I[x1, y1, z0] + I[x0, y0, z1] + I[x0, y1, z0] + I[x1, y0, z0]
                - I[x0, y0, z0]) > 0
    groups = [[i] for i in range(len(H))]
    vol = lambda b: np.prod(np.maximum(b[..., 3:] - b[..., :3], 1.0), -1)  # noqa: E731

    def row(i):
        m = np.concatenate([np.minimum(B[i, :3], B[:, :3]), np.maximum(B[i, 3:], B[:, 3:])], 1)
        g = vol(m) - vol(B[i]) - vol(B)
        g[void(m)] = np.inf
        g[dead] = np.inf
        g[i] = np.inf
        return g
    dead = np.zeros(len(H), bool)
    G = np.array([row(i) for i in range(len(H))])
    while True:
        i, j = np.unravel_index(int(np.argmin(G)), G.shape)
        if not np.isfinite(G[i, j]):
            break
        groups[i] += groups[j]
        B[i] = np.r_[np.minimum(B[i, :3], B[j, :3]), np.maximum(B[i, 3:], B[j, 3:])]
        dead[j] = True
        G[j], G[:, j] = np.inf, np.inf
        G[i] = row(i)
        G[:, i] = G[i]
    return [g for g, d in zip(groups, dead) if not d]


def rebuild(path, f4, template, edid, out):
    """path's collision made again from f4's, written to out. (shapes, bodies) or a word why not"""
    import fnvnif
    from pyffi.formats.nif import NifFormat as N
    H = piece_hulls(f4, edid)
    if not H:
        return "no solid collision in Fallout 4"
    d = fnvnif.load(str(path))
    root = d.roots[0]
    M = np.eye(4)
    moving, fixed = {}, []

    def walk(b, W):
        r, t = b.rotation, b.translation
        L = np.eye(4)
        L[:3, :3] = np.array([[r.m_11, r.m_21, r.m_31], [r.m_12, r.m_22, r.m_32], [r.m_13, r.m_23, r.m_33]]) * b.scale
        L[:3, 3] = t.x, t.y, t.z
        W = W @ L
        co = getattr(b, "collision_object", None)
        if co is not None and co.body.motion_system == 6:
            moving[fnvnif._name(b)] = (b, W)
        elif co is not None and not fnvnif._name(b).startswith("NavPart"):
            fixed.append((b, W))
        for c in getattr(b, "children", []):
            if c is not None:
                walk(c, W)
    walk(root, M)
    nodes = f4["nodes"]

    def owner(node):
        """the moving node of ours that Fallout 4 node hangs under"""
        seen = set()
        while node is not None and node not in seen:
            if node in moving:
                return node
            seen.add(node)
            node = (nodes.get(node) or {}).get("up")
        return None
    by = {}
    for V, eq, node in H:
        by.setdefault(owner(node), []).append((V, eq))
    if moving and not set(moving) & set(by):
        return "no Fallout 4 collision on the moving %s" % ", ".join(sorted(moving))
    for name in set(moving) - set(by):  # a knob: its door's shape stands for it, as in Fallout 4
        moving[name][0].collision_object = None
    n = nb = 0
    for name, hs in by.items():
        if name is None:
            continue
        b, W = moving[name]
        local = _local(hs, W)
        body = b.collision_object.body
        body.shape = list_shape(local, _first(body.shape))
        n, nb = n + len(hs), nb + 1
    for c in [c for c in root.children if c is not None and fnvnif._name(c).startswith("NavPart")]:
        root.remove_child(c)
    hs = by.get(None, [])
    material = _first(fixed[0][0].collision_object.body.shape).material if fixed else None
    host, W = fixed[0] if fixed else (root, np.eye(4))  # (the template's Workbench node)
    for b, _w in fixed:
        b.collision_object = None
    if hs:
        groups = []
        for g in nav_groups(hs):
            groups += [g[k:k + LIST] for k in range(0, len(g), LIST)]
        groups.sort(key=lambda g: -len(g))
        for k, g in enumerate(groups):
            q = N.Data()
            import io
            q.read(io.BytesIO(template))
            co = next(b for b in q.roots[0].tree() if isinstance(b, N.bhkCollisionObject))
            src = _first(co.body.shape)
            if material is not None:
                src.material = material
            co.body.shape = None
            co.body.layer = co.body.layer_copy = 2
            if moving:  # a gate's frame: with the template's mass, 500, it falls once opened, stored and placed again (door_nif.py)
                co.body.mass = 0.0
            if k == 0:
                node = host
                hs_ = _local(hs, W)
            else:
                hs_ = hs
                node = N.NiNode()
                node.name = ("NavPart%d" % k).encode()
                node.flags = 14
                node.rotation.set_identity()
                node.scale = 1.0
                root.add_child(node)
            co.body.shape = list_shape([hs_[i] for i in g], src)
            co.target = node
            node.collision_object = co
            nb += 1
        n += len(hs)
    out.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=str(out.parent), suffix=".tmp")
    os.close(fd)
    fnvnif.write(d, tmp)
    os.chmod(tmp, 0o644)
    os.replace(tmp, out)  # (a new file: a hard-linked copy elsewhere stays as it was)
    return n, nb


def _local(hs, W):
    R, t = W[:3, :3], W[:3, 3]
    return [((V - t) @ R, np.c_[eq[:, :3] @ R, eq[:, 3] + eq[:, :3] @ t]) for V, eq in hs]


def _first(shape):
    while type(shape).__name__ == "bhkListShape":
        shape = shape.sub_shapes[0]
    return shape


def one(job):
    edid, model, path, out = job
    try:
        got = rebuild(Path(path), f4_piece.cached(model, ARGS.cache) if ARGS.cache else f4_piece.read(model), TEMPLATE, edid, Path(out))
        return edid, got
    except Exception:  # noqa: BLE001
        return edid, "FAILED " + traceback.format_exc(limit=-3).replace("\n", " | ")


ARGS = TEMPLATE = None


def _init(args, template):
    """a worker started afresh (Windows) has none of main()'s globals"""
    global ARGS, TEMPLATE
    ARGS, TEMPLATE = args, template


def main():
    global ARGS, TEMPLATE
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("data")
    ap.add_argument("nv_data")
    ap.add_argument("--out", help="write the changed meshes under DIR/meshes/nvws, not into DATA")
    ap.add_argument("--cache")
    ap.add_argument("--only")
    ap.add_argument("--jobs", type=int, default=max(2, (os.cpu_count() or 4) // 2))
    ap.add_argument("--log")
    ARGS = ap.parse_args()
    import nv_own
    import spike2_convert as s2
    TEMPLATE = nv_own.Data(ARGS.nv_data).read(s2.TEMPLATE)
    data = Path(ARGS.data)
    lines = (data / "NVWorkshop" / "pieces.tsv").read_text(encoding="utf-8", errors="replace").splitlines()
    only = set(ARGS.only.lower().split(",")) if ARGS.only else None
    jobs, must = [], set()
    for l in lines[1:]:
        r = dict(zip(lines[0].split("\t"), l.split("\t")))
        p = data / "meshes" / "nvws" / (r["edid"].lower() + ".nif")
        if r["status"] == "ok" and not r.get("nvmesh") and p.exists() and (not only or r["edid"].lower() in only):
            jobs.append((r["edid"], r["model"], str(p), str((Path(ARGS.out) if ARGS.out else data) / "meshes" / "nvws" / p.name)))
            if r["collision"] == "Fallout 4's":  # (convert_all.py left it to this)
                must.add(r["edid"])
    with crew.pool(ARGS.jobs, _init, (ARGS, TEMPLATE), crew.FORK) as pool:
        got = pool.map(one, jobs, 1)
    got = [(e, "FAILED " + g if isinstance(g, str) and e in must and not g.startswith("FAILED") else g) for e, g in got]
    done = [(e, g) for e, g in got if isinstance(g, tuple)]
    if ARGS.log:
        Path(ARGS.log).write_text("".join("%s\t%s\n" % (e, "%d\t%d" % g if isinstance(g, tuple) else g) for e, g in got))
    print("f4_collision: %d pieces of %d, %d shapes (the most: %d), %d bodies (the most: %d); left: %s" % (
        len(done), len(jobs), sum(g[0] for _e, g in done), max([g[0] for _e, g in done] or [0]), sum(g[1] for _e, g in done),
        max([g[1] for _e, g in done] or [0]), dict(Counter(g.split(" on ")[0][:60] for _e, g in got if isinstance(g, str)))))
    for e, g in got:
        if isinstance(g, str) and g.startswith("FAILED"):
            print(" ", e, g)
    if any(isinstance(g, str) and g.startswith("FAILED") for _e, g in got):
        sys.exit(1)


if __name__ == "__main__":
    main()
