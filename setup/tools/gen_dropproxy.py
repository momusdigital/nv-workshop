#!/usr/bin/env python3
"""gen_dropproxy.py LAB: each converted piece's drop proxy, Fallout 4's CreateDropProxy (anonymous namespace,
0x1401fce50, decompiled 20 Dec), into the lab's Data/NVWorkshop/dropproxy.txt (game data: never in git, as snap.txt).

What F4 does (PlacementItemData::Set 0x14024b8a0 calls it for the held piece's collision bodies): for each body, over
its box, a grid of cells 0.25 Havok units wide (or the box's width when narrower), a sphere half a cell across cast
up through the body from 4 radii under the box's bottom (down from over its top for a ClampUp piece, a ceiling item)
to 4 radii past the other side; where it meets the body, a sphere at that height joins the proxy. Spheres more than
fWorkshopDropProxyMaxZDelta (1.0 Havok units, the exe's value; Fallout4.esm doesn't set it) over the lowest are left
out. The proxy is what of the piece touches the ground: its feet. The box's bottom is first raised by ZOffset, the
piece's height over its P-WS-Origin point (0 without one), so what hangs below that point isn't a foot.

Here, at Fallout 4's scale (fBS2HkScale 0.0142875: 0.25 Havok units are 17.5 game units, 1.0 is 70), against the
collision as gen_boxes.py cuts it into boxes (24 Dec: every kind of shape, where its node puts it, New Vegas's meshes too;
doors and swapped pieces had no feet):
the sphere's hit is the lowest box bottom (minus the convex radius) whose footprint, widened by the sphere's radius,
covers the cell, and that starts over the cast's start. A line: <piece form id, low 24 bits hex> <x y z> ... (model
space, game units; the plugin samples the land under these points, FootLandMax). Run with pyffi:
  PYTHONPATH=.../io_scene_niftools/dependencies python3 gen_dropproxy.py GAME/Data
"""
import re
import os
import sys
from pathlib import Path

import numpy as np

import gen_boxes

HK = 1.0 / 0.0142875          # game units per Havok unit at Fallout 4's scale
CELL = 0.25 * HK              # CreateDropProxy's cell
MAX_DZ = 1.0 * HK             # fWorkshopDropProxyMaxZDelta (exe 1.0, no esm override)


def load_origins(snap):
    """piece -> its P-WS-Origin point's z (snap.txt lines: <piece> <point> x y z rot)"""
    out = {}
    if snap.exists():
        for line in snap.read_text(errors="replace").splitlines():
            f = line.split()
            if len(f) >= 5 and f[1] == "P-WS-Origin":
                out[int(f[0], 16)] = float(f[4])
    return out


def proxy(boxes, clamp_up=False, zoff=0.0):
    lo = np.array([b[0] for b in boxes]) - np.array([[b[2]] for b in boxes])
    hi = np.array([b[1] for b in boxes]) + np.array([[b[2]] for b in boxes])
    mn, mx = lo.min(0), hi.max(0)
    if zoff < mx[2] - mn[2]:
        mn = mn.copy()
        mn[2] += zoff
    ext = mx - mn
    cx, cy = min(CELL, ext[0]) or CELL, min(CELL, ext[1]) or CELL
    nx, ny = int(ext[0] / cx) + 1, int(ext[1] / cy) + 1
    r = min(cx, cy) * 0.5
    start = (mx[2] + 4 * r) if clamp_up else (mn[2] - 4 * r)
    pts = []
    for i in range(nx):
        for j in range(ny):
            x, y = i * cx + mn[0] + r, j * cy + mn[1] + r
            cov = (lo[:, 0] - r <= x) & (hi[:, 0] + r >= x) & (lo[:, 1] - r <= y) & (hi[:, 1] + r >= y)
            if clamp_up:
                cov &= hi[:, 2] <= start
                if cov.any():
                    pts.append((x, y, float(hi[cov, 2].max())))
            else:
                cov &= lo[:, 2] >= start
                if cov.any():
                    pts.append((x, y, float(lo[cov, 2].min())))
    if not pts:
        return []
    P = np.array(pts)
    if clamp_up:
        keep = P[:, 2].max() - P[:, 2] <= MAX_DZ
    else:
        keep = P[:, 2] - P[:, 2].min() <= MAX_DZ
    return P[keep]


def main():
    lab = sys.argv[1]
    # D9: a Data folder (the first-run builder's) instead of a lab's name
    data = Path(lab)
    global ORIGINS
    ORIGINS = load_origins(data / "NVWorkshop" / "snap.txt")
    clamp = set()
    sp = data / "NVWorkshop" / "snapprops.txt"
    if sp.exists():
        for line in sp.read_text().splitlines():
            f = line.split()
            if len(f) >= 7 and not line.startswith("#") and float(f[6]) > 0:
                clamp.add(int(f[0], 16) & 0xFFFFFF)
    out, n, pts_total, none = [], 0, 0, 0
    # every piece, whatever its record is (24 Dec: only STAT records were read, so seats, beds, doors, containers and
    # stations had no feet; Fallout 4 makes a proxy for whatever is held)
    lines = (data / "NVWorkshop" / "pieces.tsv").read_text(errors="replace").splitlines()
    for l in lines[1:]:
        r = dict(zip(lines[0].split("\t"), l.split("\t")))
        mesh = gen_boxes.mesh_of(data, r) if r["status"] == "ok" else None
        if mesh is None:
            continue
        lo = int(r["fid"], 16) & 0xFFFFFF
        try:
            boxes = [(np.array(b[:3]), np.array(b[3:]), 0.0) for b in gen_boxes.boxes_of(mesh)]
        except Exception as x:
            print("%06X: %s" % (lo, x), file=sys.stderr)
            continue
        if not boxes:
            none += 1
            continue
        oz = ORIGINS.get(lo)
        P = proxy(boxes, lo in clamp, -oz if oz is not None and oz < 0 else 0.0)
        if not len(P):
            none += 1
            continue
        n += 1
        pts_total += len(P)
        out.append("%06X %s" % (lo, " ".join("%.1f %.1f %.1f" % tuple(p) for p in P)))
    dst = data / "NVWorkshop" / "dropproxy.txt"
    dst.write_text("# piece x y z ... (gen_dropproxy.py: Fallout 4's CreateDropProxy on the converted collision)\n" +
                   "\n".join(out) + "\n")
    print("dropproxy: %d pieces, %d points (%.0f a piece), %d without collision boxes, %d ClampUp: %s"
          % (n, pts_total, pts_total / max(n, 1), none, len(clamp), dst))


ORIGINS = {}
if __name__ == "__main__":
    main()
