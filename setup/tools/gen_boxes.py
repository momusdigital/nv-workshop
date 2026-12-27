#!/usr/bin/env python3
"""gen_boxes.py DATA: each piece's collision as boxes, from its built mesh, into DATA/NVWorkshop/boxes.txt (game data:
never in git, as snap.txt). The plugin refuses a placement when two pieces' boxes meet (ws_build.inc, BoxesMeet), as
Fallout 4 tests their collision (Workshop::Update 0x1401ef4e0): a shack is its walls, floor and roof, not one block.

A piece's collision is convex shapes (f4_collision.py). A box is one line; any other shape is cut into slabs along its
longer side, as many as its slant needs (CUT), so the air over a ramp and beside a slanted wall stays free. Shapes are
read where their node puts them (24 Dec: a door leaf's boxes were in the leaf's own space, up to 104 units off).
A piece on one of New Vegas's meshes (pieces.tsv's nvmesh) gets that mesh's collision, a triangle mesh cut into convex
parts first (24 Dec: it had the boxes of the Fallout 4 shape it no longer shows, or none).
A line: <piece form id, low 24 bits hex> x0 y0 z0 x1 y1 z1 (New Vegas units, the piece's own space).

  NIFPATH's python: python3 gen_boxes.py ~/nvws-build/Data [--jobs N]
"""
import os
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import crew  # noqa: E402
CUT = 24.0   # a slab for every CUT units of slant, 8 at most
MOST = 700   # boxes a piece: more, and it is cut coarser (the plugin tests them every frame a piece is held)


def slabs(V, r, cut):
    """a convex shape's boxes [(x0, y0, z0, x1, y1, z1)], its radius r in them"""
    from scipy.spatial import ConvexHull
    lo, hi = V.min(0), V.max(0)
    try:
        h = ConvexHull(V)
    except Exception:  # noqa: BLE001  (flat: its box)
        return [(*(lo - r), *(hi + r))]
    ext = hi - lo
    if h.volume > 0.85 * float(np.prod(np.maximum(ext, 0.01))):
        return [(*(lo - r), *(hi + r))]
    n = int(np.clip(np.ceil(np.sort(ext)[1] / cut), 1, 8))
    if n == 1:
        return [(*(lo - r), *(hi + r))]
    k = int(ext[1] > ext[0])
    P = V[h.simplices]
    E = np.vstack([P[:, [0, 1]], P[:, [1, 2]], P[:, [2, 0]]])
    a, d = E[:, 0], E[:, 1] - E[:, 0]
    cuts = np.linspace(lo[k], hi[k], n + 1)
    at = []
    for c in cuts:
        with np.errstate(divide="ignore", invalid="ignore"):
            t = (c - a[:, k]) / d[:, k]
        m = np.isfinite(t) & (t >= 0) & (t <= 1)
        at.append(a[m] + t[m][:, None] * d[m])
    out = []
    for i in range(n):
        Q = np.vstack([at[i], at[i + 1], V[(V[:, k] >= cuts[i] - .01) & (V[:, k] <= cuts[i + 1] + .01)]])
        if len(Q):
            out.append((*(Q.min(0) - r), *(Q.max(0) + r)))
    return out


def boxes_of(path):
    import f4_collision
    import nv_piece
    H = []
    for b in nv_piece.read(path)["bodies"]:
        for s in b["shapes"]:
            if s["kind"] == "hull":
                H.append((s["V"], s["r"]))
            elif len(s["T"]):
                H += [(P, f4_collision.RADIUS) for P in f4_collision.mesh_hulls(s["T"])]
    cut = CUT
    while True:
        B = np.array([b for V, r in H for b in slabs(V, r, cut)]).reshape(-1, 6)
        if len(B) > 1:  # those whole inside another
            big = B[np.argsort(-np.prod(B[:, 3:] - B[:, :3], axis=1))]
            keep = [i for i, b in enumerate(big) if not ((big[:i, :3] <= b[:3] + .2) & (big[:i, 3:] >= b[3:] - .2)).all(1).any()]
            B = big[keep]
        if len(B) <= MOST or cut > 400:
            return [tuple(b) for b in B]
        cut *= 2


def mesh_of(data, r):
    """the mesh pieces.tsv's row r shows: its own, or New Vegas's (nv_swap.py's copy); None when it isn't there"""
    nv = (r.get("nvmesh") or "").replace("\\", "/")
    p = data / nv if nv else data / "meshes" / "nvws" / (r["edid"].lower() + ".nif")
    return p if p.is_file() else None


def one(job):
    fid, path = job
    try:
        return fid, boxes_of(path)
    except Exception as e:  # noqa: BLE001
        print("gen_boxes: %s: %s" % (path, e))
        return fid, []


def main():
    data = Path(sys.argv[1])
    out = data / "NVWorkshop"
    jobs = []
    lines = (out / "pieces.tsv").read_text().splitlines()
    for l in lines[1:]:
        r = dict(zip(lines[0].split("\t"), l.split("\t")))
        p = mesh_of(data, r)
        if p:
            jobs.append((r["fid"], str(p)))
    with crew.pool(crew.jobs(min(8, os.cpu_count() or 1))) as pool:
        got = pool.map(one, jobs, 8)
    lines = ["%s %.1f %.1f %.1f %.1f %.1f %.1f" % (fid.lstrip("0"), *b) for fid, bs in got for b in bs]
    (out / "boxes.txt").write_text("# piece x0 y0 z0 x1 y1 z1: its collision, a box a line (gen_boxes.py)\n" +
                                   "\n".join(lines) + "\n")
    print("boxes: %d pieces of %d, %d boxes (the most: %d)" % (sum(1 for _, b in got if b), len(jobs), len(lines),
                                                             max(len(b) for _, b in got)))


if __name__ == "__main__":
    main()
