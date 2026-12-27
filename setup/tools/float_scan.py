#!/usr/bin/env python3
"""float_scan.py GAME_DATA [FORMID ...]: how far each converted piece's collision stands above the floors you can see
(11 Dec, playtest: the player floated above built platforms).

For every piece in GAME_DATA's NVWorkshop.esp (or the form IDs given, without the mod index), its mesh's level
up-facing surfaces (normal within 25 degrees of up) are sampled every 8 units. At each sample the height the player
would stand on is the highest top (plus the convex radius) of the boxes that start at or below the surface and end
between 3 under and 60 over it; samples under a taller box (inside a wall or a post) are not floor and are left out,
and so are samples with no box under them (a gap, or a surface too small to keep). Printed per piece with a floor:
form id, EDID, floor samples, the median and the worst rise of the collision over the visible floor, and the share of
floor more than 3 units under its collision, for the main floor (the level holding the most floor) and for every
level surface, then the share of open floor blocked (collision in the air over a floor where the mesh has nothing,
blocked()). Sorted by the main floor, worst first; a summary line at the end.

On a test machine (pyffi from the NifTools add-on, as border_esp.py):
  PYTHONPATH=.../io_scene_niftools/dependencies python3 float_scan.py GAME_DATA

New Vegas itself stands the player about 4-7 units above a surface (float_test.py's baseline: +4.7 on a vanilla
mesh-collision table, +7.0 on a box-collision one); this measures only what the collision adds.
"""
import struct
import sys
from pathlib import Path

import numpy as np

STEP = 8.0
RISE = 3.0  # more than this over the visible floor counts as floating
HEADROOM = 40.0
BLOCKED = 0.05  # more of a piece's open floor than this under phantom collision: reported (convert_all picks a finer voxel)


def records(b, want):
    (n,) = struct.unpack_from("<I", b, 4)
    o = 24 + n
    while o < len(b):
        size = struct.unpack_from("<I", b, o + 4)[0]
        if b[o + 8:o + 12] == b"STAT":
            r, end = o + 24, o + size
            while r < end:
                rs, fid = struct.unpack_from("<II", b, r + 4)[0], struct.unpack_from("<I", b, r + 12)[0]
                if b[r:r + 4] == b"STAT" and (not want or fid & 0xFFFFFF in want):
                    yield fid, b[r + 24:r + 24 + rs]
                r += 24 + rs
        o += size


def subs(d):
    out, o = {}, 0
    while o + 6 <= len(d):
        k, n = d[o:o + 4].decode("latin1"), struct.unpack_from("<H", d, o + 4)[0]
        out.setdefault(k, d[o + 6:o + 6 + n])
        o += 6 + n
    return out


def geometry(path):
    """(vertices, triangles, boxes [(lo, hi, radius)]) of a converted piece (model space, game units)."""
    from pyffi.formats.nif import NifFormat
    d = NifFormat.Data()
    with open(path, "rb") as f:
        d.read(f)
    Vs, Ts, off, boxes = [], [], 0, []
    for b in d.roots[0].tree():
        if isinstance(b, NifFormat.NiTriBasedGeom) and b.data is not None:
            dd = b.data
            V = np.array([(v.x, v.y, v.z) for v in dd.vertices], float)
            if isinstance(dd, NifFormat.NiTriShapeData):
                T = np.array([(t.v_1, t.v_2, t.v_3) for t in dd.triangles], int).reshape(-1, 3)
            else:
                T = np.array(dd.get_triangles(), int).reshape(-1, 3)
            if len(V) and len(T):
                Vs.append(V)
                Ts.append(T + off)
                off += len(V)
        if isinstance(b, NifFormat.bhkConvexVerticesShape):
            P = np.array([(v.x, v.y, v.z) for v in b.vertices], float) * 7.0
            boxes.append((P.min(0), P.max(0), b.radius * 7.0))
    if not Vs:
        return None, None, boxes
    return np.vstack(Vs), np.vstack(Ts), boxes


def floor_samples(V, T):
    A, B, C = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]
    N = np.cross(B - A, C - A)
    n = np.linalg.norm(N, axis=1)
    up = (n > 1e-6) & (N[:, 2] > 0.9 * np.maximum(n, 1e-9))
    A, B, C = A[up], B[up], C[up]
    pts = [(A + B + C) / 3]
    L = np.maximum(np.linalg.norm(B - A, axis=1), np.linalg.norm(C - A, axis=1))
    k = np.clip(np.ceil(L / STEP), 1, 64).astype(int)
    for m in np.unique(k):
        if m == 1:
            continue
        s = k == m
        u, v = np.meshgrid(np.arange(m + 1), np.arange(m + 1))
        keep = (u + v) <= m
        u, v = (u[keep] / m)[None, :, None], (v[keep] / m)[None, :, None]
        pts.append((A[s][:, None] + u * (B[s] - A[s])[:, None] + v * (C[s] - A[s])[:, None]).reshape(-1, 3))
    P = np.vstack(pts)
    # only surfaces a player can stand on: nothing else level within HEADROOM over it in the same 4-unit cell (the
    # joists' tops under a balcony's boards are not floor; a shack's floor under its roof is)
    cell = np.floor(P[:, :2] / 4.0).astype(np.int64)
    key = cell[:, 0] * 1_000_003 + cell[:, 1]
    order = np.lexsort((P[:, 2], key))
    keep = np.ones(len(P), bool)
    k, z = key[order], P[order, 2]
    for i in range(len(order) - 1):
        j = i + 1
        while j < len(order) and k[j] == k[i] and z[j] <= z[i] + HEADROOM:
            if z[j] > z[i] + 0.5:
                keep[order[i]] = False
                break
            j += 1
    return P[keep]


def rise(V, T, boxes, P=None):
    """the collision's rise over each visible floor sample (NaN: not floor or nothing under it)"""
    P = floor_samples(V, T) if P is None else P
    out = np.full(len(P), np.nan)
    solid = np.zeros(len(P), bool)
    for lo, hi, r in boxes:
        top = hi[2] + r
        cover = (P[:, 0] >= lo[0] - r) & (P[:, 0] <= hi[0] + r) & (P[:, 1] >= lo[1] - r) & (P[:, 1] <= hi[1] + r) \
            & (lo[2] - r <= P[:, 2] + 1.0)
        solid |= cover & (top > P[:, 2] + 60)
        stand = cover & (top >= P[:, 2] - RISE) & (top <= P[:, 2] + 60)
        out[stand] = np.fmax(out[stand], top - P[stand, 2])
    out[solid] = np.nan
    return out


PROBES = (20.0, 36.0)  # heights over a floor sample where the player's body is
OPEN = 14.0  # a probe this far from every surface of the mesh is open air


def blocked(V, T, boxes, P=None, S=None):
    """Per floor sample: (open, blocked). Open: the air over it (PROBES) is far from all of the mesh's surfaces.
    Blocked: open, yet inside a collision box, a phantom wall the player walks into (a coarse voxel box spanning a
    room: Shack Corner - Large's back third, 34 to 178 up). boxes: [(lo, hi, radius)]; S: the mesh's surface points
    (convert_all.surface_points at 4) if already made."""
    from scipy.spatial import cKDTree
    import convert_all
    P = floor_samples(V, T) if P is None else P
    tree = cKDTree(convert_all.surface_points(V, T, 4.0) if S is None else S)
    opn = np.zeros(len(P), bool)
    blk = np.zeros(len(P), bool)
    for h in PROBES:
        Q = P + (0.0, 0.0, h)
        o = tree.query(Q, distance_upper_bound=OPEN)[0] > OPEN
        inside = np.zeros(len(P), bool)
        for lo, hi, r in boxes:
            inside |= ((Q >= np.asarray(lo) - r) & (Q <= np.asarray(hi) + r)).all(1)
        opn |= o
        blk |= o & inside
    return opn, blk


def main():
    data = Path(sys.argv[1])
    want = {int(a, 16) & 0xFFFFFF for a in sys.argv[2:]}
    rows = []
    for fid, d in records((data / "NVWorkshop.esp").read_bytes(), want):
        s = subs(d)
        if "MODL" not in s:
            continue
        mesh = data / "meshes" / s["MODL"].rstrip(b"\0").decode("latin1").replace("\\", "/")
        if not mesh.exists():
            continue
        try:
            V, T, boxes = geometry(mesh)
        except Exception as x:
            print("%06X: %s" % (fid & 0xFFFFFF, x), file=sys.stderr)
            continue
        if V is None or not boxes:
            continue
        P = floor_samples(V, T)
        r = rise(V, T, boxes, P)
        ok = ~np.isnan(r)
        if ok.sum() < 4:
            continue
        # the main floor: the level holding the most floor (within 2 units), where a player mostly stands
        z = np.round(P[ok, 2])
        lv, cnt = np.unique(z, return_counts=True)
        main = np.abs(P[ok, 2] - lv[np.argmax(cnt)]) <= 2.0
        rm, ra = r[ok][main], r[ok]
        opn, blk = blocked(V, T, boxes, P)
        bshare = float(blk.sum() / max(opn.sum(), 1))
        rows.append((float((rm > RISE).mean()), float(np.median(rm)), float(lv[np.argmax(cnt)]), float((ra > RISE).mean()),
                     float(np.median(ra)), len(ra), bshare, fid & 0xFFFFFF,
                     s.get("EDID", b"").rstrip(b"\0").decode("latin1")))
    rows.sort(reverse=True)
    for mshare, mmed, mz, share, med, n, bshare, fid, edid in rows:
        print("%06X %-42s main floor z %6.1f: rise median %5.1f, over %g %3.0f%% | all %5d level samples: median %5.1f, "
              "over %g %3.0f%% | blocked %3.0f%%" % (fid, edid, mz, mmed, RISE, 100 * mshare, n, med, RISE, 100 * share,
                                                   100 * bshare))
    bad = [r for r in rows if r[0] > 0.25]
    blk = [r for r in rows if r[6] > BLOCKED]
    print("float_scan: %d pieces with a floor; %d with more than a quarter of their main floor over %g units under the "
          "collision; %d with more than %d%% of their open floor blocked by collision in the air over it"
          % (len(rows), len(bad), RISE, len(blk), 100 * BLOCKED))


if __name__ == "__main__":
    main()
