#!/usr/bin/env python3
"""mesh_audit.py DATA --nv-data NV_DATA [--cache DIR] [--out DIR] [--only EDID,...] [--all] [--jobs N]
                [--before findings.json]
Every buildable piece's converted mesh against its Fallout 4 original, and against how New Vegas sets up its own (24 Dec;
the creator: "that we ported over the meshes and items correctly"). Files only: no game. About a minute on 16 cores.

  DATA     the built Data folder (NVWorkshop.esp, NVWorkshop\\*.txt, meshes\\nvws, textures\\nvws); read only
  NV_DATA  the player's New Vegas Data (its archives: textures, the meshes swapped in)
  F4DATA   (environment) the player's Fallout 4 Data; f4_piece.py's reading of each model is kept in --cache
  --out    where findings.tsv (one line a finding, worst first), pieces.json (every number measured) and summary.txt go

The originals are read by f4_piece.py and f4_havok.py, not by the converter's reader: a shape the converter leaves out,
or a collision it draws wrong, shows here. Fallout 4's own Havok collision is the reference for what stops the player.

What is measured, by finding code:
 looks (converted pieces)
  shape_missing   Fallout 4 triangles (drawn, solid) with none of ours in their place; effect_missing: its effect shapes
                  (glass, screens, glows, fire), by kind; shape_double: two of its shapes shown by turns, both drawn
  flipped         triangles facing the other way than Fallout 4's; normals: vertex normals over 45 degrees off
  size, origin    bounds against Fallout 4's solid shapes
  smear           surface whose texture is stretched over 3 times more one way than the other, beyond Fallout 4's own
  tile            a material's own UV scale left out
  two_sided       Fallout 4 draws both sides, ours one; cutout: holes in Fallout 4's texture that ours fills (or opposite)
  texture, normalmap   a path no archive or folder has; no normal map; dlc_texture: only in a DLC's archive
  tangents, degenerate, vertexcolor
 collision (all pieces)
  col_none        Fallout 4 has solid collision, ours has none (col_extra: the opposite)
  col_body        layer, motion, quality, shape type or planes New Vegas's Havok doesn't take, or a scaled node
  walk_through    room where Fallout 4 stops the player, a shape is seen, and ours lets them through (sq units of floor)
  blocked         room a player fits in Fallout 4 and doesn't in ours (a doorway, under a roof, on a floor)
  phantom         our collision's surface over 14 units from anything seen and from Fallout 4's collision
  floor_gap       a floor Fallout 4 stands you on with nothing of ours under it; floor_step: ours over/under it by more
  floor_bumpy     our tops uneven where Fallout 4's are level
 doors             door_anim: nodes, times, angles against Fallout 4's; door_open: the way isn't clear with it open;
                  door_shut: it is, with it shut
 points, tables    point_air: a snap, wire or light point off the piece; bounds, boxes, dropproxy: a table that
                  disagrees with the mesh; furniture markers in the seat's own space (marker)
"""
import argparse
import collections
import json
import multiprocessing as mp
import os
import re
import struct
import sys
import time
import traceback
import zlib
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import f4_havok  # noqa: E402
import f4_piece  # noqa: E402
import nv_piece  # noqa: E402

CELL = 8.0        # the room grid
RADIUS = 16.0     # the player's room to the side
LOW, HIGH = 24.0, 112.0  # over the floor: what is stepped over, how tall the player is
SOLID = {1, 2, 3, 4, 9, 10, 26, 27, 28, 29}  # Fallout 4's layers that stop a character (COLL records)
NAVCUT, STAIR = 49, 31
FAR = 14.0
BASE = re.compile(r"^(fallout - |update)", re.I)

# severity: how much a player notices (3 stops or shows at once, 2 seen when near, 1 small)
SEV = dict(shape_missing=3, effect_missing=2, shape_double=3, flipped=3, normals=2, size=3, origin=3, smear=2, tile=2,
           two_sided=2, cutout=2, texture=3, normalmap=1, dlc_texture=3, tangents=1, degenerate=1, vertexcolor=1,
           col_none=3, col_extra=2, col_body=3, walk_through=3, blocked=3, phantom=2, floor_gap=3, floor_step=2,
           floor_bumpy=1, door_anim=3, door_open=3, door_shut=3, point_air=2, bounds=1, boxes=2, dropproxy=1, marker=2,
           unread=3)


# ---- geometry helpers
def area(V, T):
    return np.linalg.norm(np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]]), axis=1) / 2 if len(T) else np.zeros(0)


def fnorm(V, T):
    n = np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]])
    return n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12)


def sample(F, step):
    """points on the triangles F (n, 3, 3) at most `step` apart"""
    if not len(F):
        return np.zeros((0, 3))
    A, e1, e2 = F[:, 0], F[:, 1] - F[:, 0], F[:, 2] - F[:, 0]
    L = np.maximum(np.maximum(np.linalg.norm(e1, axis=1), np.linalg.norm(e2, axis=1)), np.linalg.norm(e2 - e1, axis=1))
    k = np.clip(np.ceil(L / step), 1, 120).astype(int)
    out = []
    for n in np.unique(k):
        m = k == n
        u, v = np.meshgrid(np.arange(n + 1), np.arange(n + 1))
        w = (u + v) <= n
        u, v = (u[w] / n)[None, :, None], (v[w] / n)[None, :, None]
        out.append((A[m][:, None] + u * e1[m][:, None] + v * e2[m][:, None]).reshape(-1, 3))
    return np.vstack(out)


class Solid:
    """a collision: hulls (planes, radius) and triangle soups. near(P): how far each point is from it (0 inside)"""

    def __init__(self, shapes):
        self.h = [s for s in shapes if s["kind"] == "hull"]
        self.m = [s for s in shapes if s["kind"] == "mesh"]
        self.F = np.vstack([s["F"] for s in self.h] + [s["T"] for s in self.m]) if shapes else np.zeros((0, 3, 3))
        self.tree = None

    def __bool__(self):
        return bool(self.h or self.m)

    def bounds(self):
        P = self.F.reshape(-1, 3)
        r = max([s["r"] for s in self.h + self.m] or [0])
        return P.min(0) - r, P.max(0) + r

    def near(self, P):
        from scipy.spatial import cKDTree
        d = np.full(len(P), 1e9)
        for s in self.h:
            lo, hi = s["V"].min(0), s["V"].max(0)
            box = np.linalg.norm(np.maximum(np.maximum(lo - P, P - hi), 0), axis=1) - s["r"]
            m = box < np.minimum(d, 200)
            if m.any():
                # (outside a corner the planes read short: never under the distance to its box)
                q = np.maximum((P[m] @ s["P"][:, :3].T + s["P"][:, 3]).max(1) - s["r"], 0)
                d[m] = np.minimum(d[m], np.maximum(q, box[m]))
        if self.m:
            if self.tree is None:
                self.tree = cKDTree(sample(np.vstack([s["T"] for s in self.m]), 4.0))
            d = np.minimum(d, np.maximum(self.tree.query(P, distance_upper_bound=200)[0] - 1.5, 0))
        return d

    def surface(self, step):
        """its outer surface's points (those inside another of its hulls left out)"""
        P, own = [], []
        for i, s in enumerate(self.h):
            q = sample(s["F"], step)
            c = s["V"].mean(0)
            u = q - c
            P.append(q + u / np.maximum(np.linalg.norm(u, axis=1, keepdims=True), 1e-9) * s["r"])
            own.append(np.full(len(q), i))
        P, own = (np.vstack(P), np.concatenate(own)) if P else (np.zeros((0, 3)), np.zeros(0, int))
        keep = np.ones(len(P), bool)
        for i, s in enumerate(self.h):
            m = keep & (own != i) & ((P > s["V"].min(0) - s["r"]) & (P < s["V"].max(0) + s["r"])).all(1)
            keep[m] = (P[m] @ s["P"][:, :3].T + s["P"][:, 3]).max(1) - s["r"] >= -0.3
        P = P[keep]
        return np.vstack([P] + [sample(s["T"], step) for s in self.m])

    def raster(self, lo, n):
        """the grid cells it fills, shrunk by a quarter cell so a face on a cell's edge fills one side only"""
        G = np.zeros(n, bool)
        x = [lo[k] + (np.arange(n[k]) + 0.5) * CELL for k in range(3)]
        for s in self.h:
            a = np.clip(np.floor((s["V"].min(0) - s["r"] - lo) / CELL).astype(int), 0, n)
            b = np.clip(np.ceil((s["V"].max(0) + s["r"] - lo) / CELL).astype(int) + 1, 0, n)
            if (b <= a).any():
                continue
            g = np.stack(np.meshgrid(*[x[k][a[k]:b[k]] for k in range(3)], indexing="ij"), -1)
            d = (g @ s["P"][:, :3].T + s["P"][:, 3]).max(-1) - s["r"]
            G[a[0]:b[0], a[1]:b[1], a[2]:b[2]] |= d < CELL * 0.3
        if self.m:
            G |= raster_points(sample(np.vstack([s["T"] for s in self.m]), 5.0), lo, n)
        return G


def raster_points(P, lo, n):
    G = np.zeros(n, bool)
    i = np.floor((P - lo) / CELL).astype(int)
    i = i[((i >= 0) & (i < n)).all(1)]
    G[tuple(i.T)] = True
    return G


def fits(G):
    """per cell: a player standing with the feet on this cell's bottom has room (RADIUS across, LOW..HIGH up)"""
    from scipy import ndimage
    r = int(RADIUS / CELL)
    y, x = np.mgrid[-r:r + 1, -r:r + 1]
    disk = (x * x + y * y <= (r + 0.3) ** 2)[:, :, None]
    D = ndimage.binary_dilation(G, structure=disk)
    a, b = int(LOW / CELL), int(HIGH / CELL)
    pad = np.concatenate([D, np.zeros(D.shape[:2] + (b,), bool)], 2)
    c = np.concatenate([np.zeros(D.shape[:2] + (1,), int), np.cumsum(pad, 2)], 2)
    k = np.arange(G.shape[2])
    return (c[:, :, k + b] - c[:, :, k + a]) == 0


def regions(D, lo):
    """the floor areas (sq units) of 3D cell set D's blobs, seen from above and with one-cell slivers gone, largest first:
    [(area, centre x, y, z)]"""
    from scipy import ndimage
    F = D.any(2)
    F = ndimage.binary_opening(np.pad(F, 1), structure=np.ones((3, 3)))[1:-1, 1:-1]
    lab, n = ndimage.label(F, structure=np.ones((3, 3)))
    out = []
    for i in range(1, n + 1):
        ij = np.argwhere(lab == i)
        z = np.argwhere(D[tuple(ij.mean(0).round().astype(int))])
        zz = float(z.min()) if len(z) else float(np.argwhere(D[lab == i])[:, 1].min())
        c = lo[:2] + (ij.mean(0) + 0.5) * CELL
        out.append((float(len(ij)) * CELL ** 2, *c.round(0).tolist(), round(lo[2] + zz * CELL)))
    return sorted(out, reverse=True)


# ---- textures
_tex = {}


def dds_alpha(data, rel):
    """the alpha channel of a texture (None: can't be read or opaque), from the DATA folder or New Vegas's archives"""
    if rel in _tex:
        return _tex[rel]
    import io
    from PIL import Image
    a = None
    try:
        p = Path(data) / rel.replace("\\", "/")
        b = p.read_bytes() if p.exists() else nvdata().read(rel)
        im = np.asarray(Image.open(io.BytesIO(b)).convert("RGBA"))
        a = im[..., 3] if im[..., 3].min() < 250 else None
    except Exception:  # noqa: BLE001
        pass
    _tex[rel] = a
    return a


def holes(a, UV, T, thr):
    """the share of the triangles' own texels under the test"""
    if a is None or UV is None or not len(T):
        return 0.0
    q = np.concatenate([UV[T].mean(1), UV[T].mean(1) * .5 + UV[T[:, 0]] * .5, UV[T].mean(1) * .5 + UV[T[:, 1]] * .5,
                        UV[T].mean(1) * .5 + UV[T[:, 2]] * .5])
    h, w = a.shape
    px = np.floor(np.mod(q, 1.0) * [w, h]).astype(int) % [w, h]
    return float((a[px[:, 1], px[:, 0]] <= thr).mean())


_nv = None


def nvdata():
    global _nv
    if _nv is None or _nv[0] != os.getpid():
        import nv_own
        _nv = (os.getpid(), nv_own.Data(ARGS.nv_data))
    return _nv[1]


def stretch(V, UV, T):
    """per triangle: the texture's longer over its shorter size on the surface (1 square), and its area"""
    e1, e2 = V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]]
    u1, u2 = UV[T[:, 1]] - UV[T[:, 0]], UV[T[:, 2]] - UV[T[:, 0]]
    l1 = np.linalg.norm(e1, axis=1)
    x = e1 / np.maximum(l1, 1e-9)[:, None]
    n = np.cross(e1, e2)
    a = np.linalg.norm(n, axis=1)
    y = np.cross(n / np.maximum(a, 1e-9)[:, None], x)
    E = np.zeros((len(T), 2, 2))
    E[:, 0, 0], E[:, 0, 1], E[:, 1, 1] = l1, (e2 * x).sum(1), (e2 * y).sum(1)
    ok = (a > 1e-3) & (l1 > 1e-6)
    r = np.ones(len(T))
    J = np.stack([u1, u2], 2)[ok] @ np.linalg.inv(E[ok])
    sv = np.linalg.svd(J, compute_uv=False)
    r[ok] = sv[:, 0] / np.maximum(sv[:, 1], sv[:, 0] * 1e-3 + 1e-12)
    return r, a / 2


# ---- one piece
def esp_models(data):
    """fid -> (record type, model, OBND, MNAM) of NVWorkshop.esp"""
    b = (Path(data) / "NVWorkshop.esp").read_bytes()
    out, o = {}, 24 + struct.unpack_from("<I", b, 4)[0]
    while o < len(b):
        t, size = b[o:o + 4], struct.unpack_from("<I", b, o + 4)[0]
        if t == b"GRUP":
            o += 24
            continue
        flags, fid = struct.unpack_from("<II", b, o + 8)
        d = b[o + 24:o + 24 + size]
        if flags & 0x40000:
            d = zlib.decompress(d[4:])
        q, r = 0, {}
        while q + 6 <= len(d):
            k, n = d[q:q + 4].decode("latin1"), struct.unpack_from("<H", d, q + 4)[0]
            r.setdefault(k, d[q + 6:q + 6 + n])
            q += 6 + n
        if "MODL" in r:
            out[fid & 0xFFFFFF] = (t.decode(), r["MODL"].rstrip(b"\0").decode("latin1"),
                                   struct.unpack("<6h", r["OBND"]) if len(r.get("OBND", b"")) == 12 else None,
                                   struct.unpack("<I", r["MNAM"][:4])[0] if len(r.get("MNAM", b"")) >= 4 else None)
        o += 24 + size
    return out


def effect_kind(s):
    if refraction(s):
        return "haze"
    if s["vis"]:
        return "shown when on"
    t = ((s["tex"] or [""])[0] + " " + s["mat"] + " " + s["name"]).lower()
    for k, rx in (("glass", r"exteriorglass|glassfor|workstationchem|eatotronic|jukebox01\.bgem"),
                  ("screen", r"screen|tvanim|terminaltext"), ("fire", r"fire|flame|ember|smoke|vapor"),
                  ("water", r"fluid|splash|cwhite|water"), ("lit part", r"glassglow|white_bright|radio1|light")):
        if re.search(rx, t):
            return k
    return "glow"


def refraction(s):
    """a shape that bends what is behind it (heat, water): a normal map for its colour, or the material says so"""
    b = s["bgsm"] or {}
    t = (b.get("tex", {}).get("diffuse") if b else None) or (s["tex"] or [""])[0]
    return bool(b.get("refraction")) or t.lower().endswith(("_n.dds",))


def split_f4(d):
    """an original's shapes: (solid ones it draws, effect ones, [(name, why)] left out as Fallout 4 itself hides them)"""
    solid, eff, out = [], [], []
    for s in d["shapes"]:
        if s["V"] is None or not len(s["T"]):
            continue
        if s["name"].startswith("EditorMarker") or any(p.startswith("EditorMarker") for p in s["path"]):
            continue
        if s["hidden"]:
            out.append((s["name"], "hidden"))
        elif not (s["mat"] or any(s["tex"])):
            out.append((s["name"], "no material"))
        elif s["shader"] == "BSEffectShaderProperty" or s["mat"].lower().endswith(".bgem") or refraction(s):
            eff.append(s)
        elif any(k in ("BSDamageStage", "BSBlastNode") for k in s["kinds"]):
            out.append((s["name"], "damage stage"))
        elif s["switch"] not in (None, 0):
            out.append((s["name"], "switch"))
        else:
            solid.append(s)
    return solid, eff, out


def stack(ss, keys=("V", "N", "UV")):
    o, off = {k: [] for k in keys}, 0
    T, who = [], []
    for i, s in enumerate(ss):
        for k in keys:
            o[k].append(s[k] if s[k] is not None else np.zeros((len(s["V"]), 2 if k == "UV" else 3)))
        T.append(s["T"] + off)
        who.append(np.full(len(s["T"]), i))
        off += len(s["V"])
    return [np.vstack(o[k]) for k in keys] + [np.vstack(T), np.concatenate(who)]


def drawn_twice(c, x, y):
    """ours (its triangles' centres c) draws the shape x as well as y, though the two may share triangles"""
    from scipy.spatial import cKDTree
    a, b = x["V"][x["T"]].mean(1), y["V"][y["T"]].mean(1)
    n = np.array([len(i) for i in cKDTree(c).query_ball_point(a, 0.25)])
    both = np.array([len(i) for i in cKDTree(np.vstack([a, b])).query_ball_point(a, 0.25)])
    return float((n >= both).mean()) > 0.5


def looks(f4, nv, F, M, edid=""):
    """a converted piece's drawn shapes against Fallout 4's"""
    from scipy.spatial import cKDTree
    solid, eff, _hid = split_f4(f4)
    solid = [s for s in solid if s["name"] not in f4_piece.STATE.get(edid.lower(), {})]
    if not solid or not nv["shapes"]:
        F("shape_missing", 1e6, "nothing drawn" if not nv["shapes"] else "no solid shape in Fallout 4")
        return
    V4, N4, U4, T4, W4 = stack(solid)
    V, N, _U, T, W = stack(nv["shapes"])
    a4, a = area(V4, T4), area(V, T)
    M.update(f4_tris=len(T4), tris=len(T), f4_area=float(a4.sum()), area=float(a.sum()), f4_shapes=len(solid), shapes=len(nv["shapes"]))
    real4, real = a4 > 1e-4, a > 1e-4
    M["degenerate"] = int((~real).sum())
    if (~real).sum() > (~real4).sum() + 4:
        F("degenerate", int((~real).sum() - (~real4).sum()), "%d triangles without area, %d in Fallout 4" % ((~real).sum(), (~real4).sum()))
    # triangles matched by their centre, then by their facing
    c4, c = V4[T4].mean(1), V[T].mean(1)
    n4, n = fnorm(V4, T4), fnorm(V, T)
    # ends, not only the centre: two triangles can share a centre
    d, j = cKDTree(c).query(c4, k=min(4, len(c)), distance_upper_bound=0.25)
    d, j = d.reshape(len(c4), -1), j.reshape(len(c4), -1)
    jj = np.minimum(j, len(c) - 1)
    dot = np.where(d < 0.25, (n[jj] * n4[:, None]).sum(2), -9)
    best = dot.max(1)
    miss, flip = real4 & (best == -9), real4 & (best > -9) & (best < -0.5)
    if a4[miss].sum() > max(20.0, 0.002 * a4.sum()):
        by = collections.Counter()
        for i in np.unique(W4[miss]):
            by[solid[i]["name"]] += float(a4[miss & (W4 == i)].sum())
        F("shape_missing", a4[miss].sum(), "%.0f%% of its surface: %s" % (100 * a4[miss].sum() / a4.sum(),
                                                                       ", ".join("%s %.0f" % x for x in by.most_common(4))))
    if a4[flip].sum() > max(20.0, 0.002 * a4.sum()):
        F("flipped", a4[flip].sum(), "%.1f%% of its surface faces the other way" % (100 * a4[flip].sum() / a4.sum()))
    # extra: ours with no original (the retexture's split shapes keep their triangles, so there should be none)
    every = [c4] + [s["V"][s["T"]].mean(1) for s in eff]
    d2, _ = cKDTree(np.vstack(every)).query(c, distance_upper_bound=0.25)
    ex = real & ~np.isfinite(d2)
    M["extra_area"] = float(a[ex].sum())
    if a[ex].sum() > max(20.0, 0.002 * a4.sum()):
        F("shape_missing", a[ex].sum(), "ours has surface Fallout 4 hasn't")
    # shapes Fallout 4 shows by turns, over each other
    vis = [s for s in solid if s["vis"]]
    for i, s in enumerate(vis):
        for q in vis[i + 1:]:
            lo, hi = np.maximum(s["V"].min(0), q["V"].min(0)), np.minimum(s["V"].max(0), q["V"].max(0))
            vol = lambda x: np.prod(np.maximum(np.ptp(x["V"], axis=0), 1))  # noqa: E731
            if (hi > lo).all() and np.prod(np.maximum(hi - lo, 1)) > 0.6 * min(vol(s), vol(q)) and \
                    re.search(r"broken|dark|burned|002|_off", (s["name"] + q["name"]).lower()) and \
                    all(drawn_twice(c, x, y) for x, y in ((s, q), (q, s))):
                F("shape_double", min(area(s["V"], s["T"]).sum(), area(q["V"], q["T"]).sum()), "%s and %s" % (s["name"], q["name"]))
    # vertex normals, by place
    tr = cKDTree(V)
    dv, jv = tr.query(V4, k=min(8, len(V)), distance_upper_bound=0.05)
    dv, jv = dv.reshape(len(V4), -1), np.minimum(jv.reshape(len(V4), -1), len(V) - 1)
    ndot = np.where(np.isfinite(dv), (N[jv] * N4[:, None]).sum(2), -9).max(1)
    has = ndot > -9
    if has.any() and (np.linalg.norm(N4, axis=1) > 0.5).any():
        bad = float((ndot[has] < 0.7).mean())
        M["normals_off"] = bad
        if bad > 0.01:
            F("normals", 100 * bad, "%.1f%% of vertices with a normal over 45 degrees off" % (100 * bad))
    # size and place
    lo4, hi4, lo, hi = V4.min(0), V4.max(0), V.min(0), V.max(0)
    ds, dc = np.abs((hi - lo) - (hi4 - lo4)).max(), np.abs((hi + lo) / 2 - (hi4 + lo4) / 2).max()
    M["size_off"], M["origin_off"] = float(ds), float(dc)
    if ds > 1:
        F("size", ds, "%s, Fallout 4 %s" % ("x".join("%.0f" % x for x in hi - lo), "x".join("%.0f" % x for x in hi4 - lo4)))
    elif dc > 1:
        F("origin", dc, "centre %.1f units off" % dc)
    # what Fallout 4 draws with its effect shader
    kinds = collections.defaultdict(float)
    for s in eff:
        ce = s["V"][s["T"]].mean(1)
        got = np.isfinite(cKDTree(c).query(ce, distance_upper_bound=0.25)[0])
        if got.mean() < 0.5:
            kinds[effect_kind(s)] += float(area(s["V"], s["T"]).sum())
    for k, v in kinds.items():
        F("effect_missing", v, ", ".join(sorted({s["name"] for s in eff if effect_kind(s) == k})[:4]), sub=k)
    # shape by shape: our shape's Fallout 4 material, from the triangles it covers
    d3, j3 = cKDTree(c4).query(c, distance_upper_bound=0.25)
    for i, s in enumerate(nv["shapes"]):
        m = (W == i) & np.isfinite(d3) & real
        if not m.any():
            continue
        src = solid[np.bincount(W4[j3[m]]).argmax()]
        A, b = float(a[m].sum()), src["bgsm"] or {}
        two4 = bool(b.get("two")) if b else src["two"]
        if two4 and not s["two"]:
            F("two_sided", A, "%s" % s["name"])
        ours_nv = bool(s["tex"]) and "\\nvws\\" not in s["tex"][0]
        # the texture's stretch
        if s["UV"] is not None:
            r, ar = stretch(s["V"], s["UV"], s["T"])
            r0, ar0 = stretch(src["V"], src["UV"] * np.array(b.get("uvs") or (1, 1)), src["T"])
            sm = float(ar[r > 3].sum())
            sm0 = float(ar0[r0 > 3].sum() / max(ar0.sum(), 1e-9))
            M["smear"] = M.get("smear", 0.0) + sm
            if sm > 60 and sm / max(ar.sum(), 1e-9) > sm0 + 0.05:
                F("smear", sm, "%s: %.0f%% of it (%.0f%% in Fallout 4), on %s" % (
                    s["name"], 100 * sm / ar.sum(), 100 * sm0, (s["tex"] or ["?"])[0].rsplit("\\", 1)[-1]))
        if b and not ours_nv and (abs(b["uvs"][0] - 1) > 1e-3 or abs(b["uvs"][1] - 1) > 1e-3):
            # is the scale in our UVs already?
            k = np.ptp(s["UV"], axis=0) / np.maximum(np.ptp(src["UV"], axis=0), 1e-6)
            if np.abs(k - np.array(b["uvs"])).max() > 0.05 * max(b["uvs"]):
                F("tile", A, "%s: Fallout 4 repeats the picture %gx%g" % (s["name"], *b["uvs"]))
        # holes
        t4 = (b.get("test") if b else (src["alpha"][0] & 0x200 if src["alpha"] else 0))
        ref4 = b.get("ref", 128) if b else (src["alpha"][1] if src["alpha"] else 128)
        h4 = 0.0
        if t4:
            dp = (b.get("tex", {}).get("diffuse") if b else None) or (src["tex"] or [""])[0]
            h4 = holes(f4_alpha(dp), U4, T4[j3[m]], ref4)
        h = holes(dds_alpha(ARGS.data, s["tex"][0]), s["UV"], s["T"], s["alpha"][1]) if s["alpha"] and s["alpha"][0] & 0x200 and s["tex"] else 0.0
        if h4 > 0.08 and h < 0.02:
            F("cutout", A * h4, "%s: %.0f%% holes in Fallout 4, none in ours (%s)" % (s["name"], 100 * h4, s["tex"][0].rsplit("\\", 1)[-1]))
        elif h > 0.08 and h4 < 0.02:
            F("cutout", A * h, "%s: solid in Fallout 4, %.0f%% holes in ours (%s)" % (s["name"], 100 * h, s["tex"][0].rsplit("\\", 1)[-1]))
        # Fallout 4's own vertex shading
        if src.get("C") is not None and src["vcflag"] and s["C"] is None and float(src["C"][:, :3].mean()) < 0.9:
            F("vertexcolor", A, "%s: Fallout 4 shades it by vertex colours (mean %.2f), ours has none" % (s["name"], src["C"][:, :3].mean()))


_f4a = {}


def f4_alpha(p):
    p = (p or "").replace("/", "\\")
    p = p if p.lower().startswith("textures\\") else "Textures\\" + p
    if p not in _f4a:
        try:
            import dds
            a = dds.load(f4_piece.f4().read(p))[..., 3]
            _f4a[p] = a if a.min() < 250 else None
        except Exception:  # noqa: BLE001
            _f4a[p] = None
    return _f4a[p]


def surface_checks(nv, F, M, own):
    """what New Vegas needs of any shape: its textures, tangents, orientation"""
    for s in nv["shapes"]:
        A = float(area(s["V"], s["T"]).sum())
        if s["shader"] == "BSShaderPPLightingProperty":
            for k, t in enumerate(s["tex"]):
                if not t:
                    continue
                t = t if t.startswith("textures\\") else "textures\\" + t
                here = (Path(ARGS.data) / t.replace("\\", "/")).exists()
                arc = TEX.get(t)
                if not here and not arc:
                    F("texture" if k < 2 else "normalmap", A, "%s slot %d: %s is nowhere" % (s["name"], k, t))
                elif not here and arc != "base":
                    F("dlc_texture", A, "%s: %s is only in %s" % (s["name"], t, arc))
            if not s["tex"] or not s["tex"][0]:
                F("texture", A, "%s: no colour map" % s["name"])
            if len(s["tex"]) < 2 or not s["tex"][1]:
                F("normalmap", A, "%s: no normal map" % s["name"])
            if own and s["tan"] is None:
                F("tangents", A, "%s: none" % s["name"])
        if own and s["N"] is not None and len(s["T"]):
            gn = fnorm(s["V"], s["T"])
            ar = area(s["V"], s["T"])
            back = ar[((gn * s["N"][s["T"]].mean(1)).sum(1) < -0.2)].sum()
            M["against_normals"] = M.get("against_normals", 0.0) + float(back)
            if s["tan"] is not None:
                bad = (~np.isfinite(s["tan"]).all(1) | (np.linalg.norm(s["tan"], axis=1) < 0.5))[np.unique(s["T"])]
                if bad.mean() > 0.02:
                    F("tangents", A * float(bad.mean()), "%s: %.0f%% of vertices without one" % (s["name"], 100 * bad.mean()))


def nv_solids(nv, swing=None):
    """our collision as one Solid, doors' leaves at rest or turned by swing {node: 4x4 (model space)}"""
    out = []
    for b in nv["bodies"]:
        X = None
        for n in [b["node"]] + b["path"]:
            if swing and n in swing:
                X = swing[n]
                break
        for s in b["shapes"]:
            if X is not None:
                R, t = X[:3, :3], X[:3, 3]
                s = dict(s)
                for k in ("V", "F", "T"):
                    if k in s:
                        s[k] = s[k] @ R.T + t
                if "P" in s:
                    q = s["P"][:, :3] @ R.T
                    s["P"] = np.c_[q, s["P"][:, 3] - q @ t]
            out.append(s)
    return Solid(out)


def f4_solids(cols, layers=SOLID):
    out = []
    for s in cols:
        if s["layer"] not in layers:
            continue
        if "T" in s and len(s["T"]):
            out.append(dict(kind="mesh", T=s["T"], r=s["r"]))
        elif "V" in s and len(s["V"]) >= 1:
            h = nv_piece._hull(s["V"], s["r"], 0) if len(np.unique(s["V"].round(4), axis=0)) > 3 else \
                nv_piece._hull(np.vstack([s["V"] + e for e in np.vstack([np.eye(3), -np.eye(3)]) * 0.05]), s["r"], 0)
            out.append(h)
    return Solid(out)


def tops(S, lo, n, step=8.0):
    """[(x index, y index, z)] standable surface heights of a Solid: a ray down the middle of each column, every surface
    facing up within 46 degrees, highest first"""
    F = S.F
    if not len(F):
        return {}
    N = np.cross(F[:, 1] - F[:, 0], F[:, 2] - F[:, 0])
    N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-12)
    up = np.abs(N[:, 2]) > 0.69
    # hulls' faces carry their radius; a soup's either side counts (it is two-sided to a character)
    r = np.concatenate([np.full(len(s["F"]), s["r"]) for s in S.h] + [np.full(len(s["T"]), s["r"]) for s in S.m])
    out = collections.defaultdict(list)
    for q, rr in zip(F[up], r[up]):
        a, b, c = q
        i0 = np.maximum(np.ceil((q[:, :2].min(0) - lo[:2]) / step - 0.5).astype(int), 0)
        i1 = np.minimum(np.floor((q[:, :2].max(0) - lo[:2]) / step - 0.5).astype(int), np.array(n[:2]) - 1)
        if (i1 < i0).any():
            continue
        X, Y = np.meshgrid(np.arange(i0[0], i1[0] + 1), np.arange(i0[1], i1[1] + 1), indexing="ij")
        px, py = lo[0] + (X + 0.5) * step, lo[1] + (Y + 0.5) * step
        den = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
        if abs(den) < 1e-9:
            continue
        w0 = ((b[1] - c[1]) * (px - c[0]) + (c[0] - b[0]) * (py - c[1])) / den
        w1 = ((c[1] - a[1]) * (px - c[0]) + (a[0] - c[0]) * (py - c[1])) / den
        ok = (w0 >= -1e-6) & (w1 >= -1e-6) & (w0 + w1 <= 1 + 1e-6)
        z = w0 * a[2] + w1 * b[2] + (1 - w0 - w1) * c[2]
        for x, y, zz in zip(X[ok], Y[ok], z[ok]):
            out[x, y].append(zz + rr)
    return out


def collide(f4, cols, nv, F, M, swapped, door):
    """our collision against Fallout 4's and what is seen"""
    S4, S = f4_solids(cols), nv_solids(nv)
    M["f4_col"] = sorted({s["kind"] for s in cols if s["layer"] in SOLID})
    M["navcut"] = sum(s["layer"] == NAVCUT for s in cols)
    see = np.vstack([s["V"][s["T"]] for s in nv["shapes"] if len(s["T"])]) if nv["shapes"] else np.zeros((0, 3, 3))
    for b in nv["bodies"]:
        odd = []
        leaf = b["motion"] == 6
        if b["layer"] != 2:
            odd.append("layer %d" % b["layer"])
        if (b["motion"], b["quality"]) not in ((7, 1), (6, 2)) or leaf != bool(door and b["node"] in door):
            odd.append("motion %d quality %d" % (b["motion"], b["quality"]))
        if any(t.startswith("unread") for t in b["types"]):
            odd.append("+".join(b["types"]))
        if abs(b["scale"] - 1) > 0.01:
            odd.append("on a node scaled %.2f" % b["scale"])
        bp = sum(s.get("badplanes", 0) for s in b["shapes"])
        if bp:
            odd.append("%d planes that cut their own hull" % bp)
        if not b["shapes"]:
            odd.append("no shape")
        if any(s["r"] > 3 for s in b["shapes"] if s["kind"] == "hull" and "bhkConvexVerticesShape" in b["types"]):
            odd.append("radius %.1f" % max(s["r"] for s in b["shapes"]))
        if odd:
            F("col_body", 1, "%s: %s" % (b["node"], ", ".join(odd)))
    M["mats"] = dict(collections.Counter(str(s["mat"]) for b in nv["bodies"] for s in b["shapes"]))
    if not S and not S4:
        return
    lo, hi = zip(*([x.bounds() for x in (S, S4) if x] + [(see.min((0, 1)), see.max((0, 1)))]))
    lo, hi = np.min(lo, 0), np.max(hi, 0)
    if not S4:
        if not swapped and np.sort(hi - lo)[0] > 12:
            F("col_extra", float(np.prod(hi - lo) ** (1 / 3)), "Fallout 4 has no solid collision here, ours is %s" % "x".join("%.0f" % x for x in hi - lo))
        return
    if not S:
        if swapped and hi[2] - lo[2] < 20:  # a rug: New Vegas's own has none either
            return
        F("col_none", float(np.prod((hi - lo)[:2])), "Fallout 4: %s" % ", ".join(M["f4_col"]))
        return
    if swapped:  # New Vegas's own mesh, New Vegas's own collision: only its body is ours
        return
    from scipy.spatial import cKDTree
    seen = cKDTree(sample(see, 5.0))
    # phantom: our surface away from both
    P = S.surface(8.0)
    away = (S4.near(P) > FAR) & (seen.query(P, distance_upper_bound=200)[0] > FAR + 2)
    M["phantom"] = float(away.mean())
    if away.sum() >= 12 and away.mean() > 0.01:
        q = P[away]
        F("phantom", 64.0 * away.sum(), "%.0f%% of our collision's surface, round (%.0f %.0f %.0f), up to %.0f units off" % (
            100 * away.mean(), *np.median(q, 0), S4.near(q).max()))
    # room for a player
    g0 = lo - CELL * 6
    n = np.ceil((hi + CELL * 6 - g0) / CELL).astype(int)
    g0[2] = lo[2] - 0.01
    n[2] = int(np.ceil((hi[2] - g0[2]) / CELL)) + 2
    G4, G, Gs = S4.raster(g0, n), S.raster(g0, n), raster_points(sample(see, 5.0), g0, n)
    f4f, f, fs = fits(G4), fits(G), fits(Gs)
    # standing somewhere: on the ground at its foot, or on Fallout 4's floor (its top in this cell or the one under)
    stand = np.zeros(n, bool)
    stand[:, :, 0] = True
    t4 = tops(S4, g0, n)
    for (x, y), zs in t4.items():
        for z in zs:
            k = int(np.floor((z - g0[2]) / CELL + 0.3))
            if 0 <= k < n[2]:
                stand[x, y, k] = True
    # (a cell either way in height is the grid's own error: a slab 23 or 25 over the ground)
    near = lambda A: A | np.concatenate([A[:, :, 1:], A[:, :, -1:]], 2) | np.concatenate([A[:, :, :1], A[:, :, :-1]], 2)  # noqa: E731
    blocked = stand & f4f & fs & ~near(f)
    through = stand & ~near(f4f) & ~near(fs) & f
    rb, rt = regions(blocked, g0), regions(through, g0)
    M["blocked"], M["walk_through"] = sum(r[0] for r in rb), sum(r[0] for r in rt)
    room = max(float((stand & f4f).any(2).sum()) * 64, 1)
    if rb and rb[0][0] >= 1500:
        F("blocked", M["blocked"], "%d places, the largest %.0f sq units round (%.0f %.0f %.0f); %.0f%% of the room" % (
            len(rb), *rb[0], 100 * M["blocked"] / room))
    if rt and rt[0][0] >= 1500:
        F("walk_through", M["walk_through"], "%d places, the largest %.0f sq units round (%.0f %.0f %.0f)" % (len(rt), *rt[0]))
    # the floors: Fallout 4's standable tops with headroom against ours
    t = tops(S, g0, n)
    diff, gap, tot = [], [], 0
    for (x, y), zs in t4.items():
        for z in sorted(set(np.round(zs, 1))):
            k = int(np.floor((z - g0[2]) / CELL + 0.3))
            if z - lo[2] < 6 or not (0 <= k < n[2]) or not f4f[x, y, k]:
                continue
            tot += 1
            o = [q for q in t.get((x, y), []) if abs(q - z) <= 40] or \
                [q for i in (-1, 0, 1) for j in (-1, 0, 1) for q in t.get((x + i, y + j), []) if abs(q - z) <= 8]  # (an edge)
            if not o:
                gap.append((x, y, z))
            else:
                diff.append((x, y, min(o, key=lambda q: abs(q - z)) - z, z))
    M["floor_cells"] = tot
    if gap and len(gap) * 64 >= 1200 and len(gap) / tot > 0.03:
        q = np.median(np.array(gap), 0)
        F("floor_gap", len(gap) * 64.0, "%.0f%% of its floor, round (%.0f %.0f %.0f)" % (
            100 * len(gap) / tot, *(g0[:2] + (q[:2] + 0.5) * CELL), q[2]))
    if diff:
        D = np.array(diff)
        M["floor_median"], M["floor_p95"] = float(np.median(D[:, 2])), float(np.percentile(np.abs(D[:, 2]), 95))
        if tot * 64 >= 1200:
            big = np.abs(D[:, 2]) > 6
            if big.mean() > 0.1:
                F("floor_step", 64.0 * big.sum(), "%.0f%% of its floor over 6 units off (median %+.1f)" % (100 * big.mean(), np.median(D[big, 2])))


def _rot(ax, a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]]) if ax == 0 else np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]]) if ax == 1 \
        else np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def _key_end(g, last=True):
    k = list(g.keys)
    return float(k[-1 if last else 0].value) if k else 0.0


def doors(f4, cols, nv, F, M):
    """a door's animation against Fallout 4's, and the way through with it open and shut"""
    ours = {n: (t, q) for n, t, q in nv["seqs"]}
    f4s = {n: (t, nodes) for n, t, nodes, _c in f4["seqs"]}
    if "Open" not in f4s:
        return None
    if set(ours) != {"Open", "Close"}:
        F("door_anim", 1, "sequences %s" % (sorted(ours) or "none"))
        return None
    swing, angles = {}, {}
    for which in ("Open", "Close"):
        t, q = ours[which]
        if abs(t - f4s[which][0]) > 0.02:
            F("door_anim", 1, "%s takes %.2f s, %.2f in Fallout 4" % (which, t, f4s[which][0]))
        for cb in q.controlled_blocks:
            node = nv_piece.zs(cb.node_name)
            td = cb.interpolator.data
            e = [_key_end(g) for g in td.xyz_rotations]
            tr = list(td.translations.keys)
            angles[which, node] = (np.degrees(e).round(0).tolist(), [round(float(x), 1) for x in (tr[-1].value.x, tr[-1].value.y, tr[-1].value.z)] if tr else None)
            if which == "Open" and node in nv["nodes"]:
                W = nv["nodes"][node]
                up = next((nv["nodes"][p] for b in nv["bodies"] if b["node"] == node for p in b["path"][:1]), np.eye(4))
                L = np.eye(4)
                L[:3, :3] = _rot(2, e[2]) @ _rot(1, e[1]) @ _rot(0, e[0])
                L[:3, 3] = (tr[-1].value.x, tr[-1].value.y, tr[-1].value.z) if tr else (np.linalg.inv(up) @ W)[:3, 3]
                swing[node] = up @ L @ np.linalg.inv(W)
    M["door"] = {"%s %s" % k: v for k, v in angles.items()}
    lost = set(f4s["Open"][1]) - {k[1] for k in angles}
    if lost:
        F("door_anim", 1, "%s doesn't move" % ", ".join(sorted(lost)))
    return swing


def door_way(nv, swing, F, M, edid):
    """walk through the closed and the open door: the leaf's middle, across it"""
    leaf = [b for b in nv["bodies"] if b["motion"] == 6]
    if not leaf:
        F("door_shut", 1, "the leaf has no collision")
        return
    P = np.vstack([s["V"] for b in leaf for s in b["shapes"]])
    lo, hi = P.min(0), P.max(0)
    ax = int(np.argmin((hi - lo)[:2]))  # the way through
    o = 1 - ax
    allS, openS = nv_solids(nv), nv_solids(nv, swing)
    lo2, hi2 = allS.bounds()

    def clear(S):
        """the widest run of the leaf's width a player's middle can cross at"""
        w = np.arange(lo[o] - 40, hi[o] + 40, 4.0)
        ok = []
        for x in w:
            g = np.stack(np.meshgrid(np.arange(lo2[ax] - 30, hi2[ax] + 31, 2.0), np.arange(-14, 15, 7.0),
                                     np.arange(max(lo2[2], lo[2]) + 30, max(lo2[2], lo[2]) + 112, 12.0), indexing="ij"), -1).reshape(-1, 3)
            Q = np.zeros_like(g)
            Q[:, ax], Q[:, o], Q[:, 2] = g[:, 0], x + g[:, 1], g[:, 2]
            ok.append(S.near(Q).min() > 0.0)
        ok = np.array(ok)
        inside = (w >= lo[o] + 8) & (w <= hi[o] - 8)
        return float(4.0 * (ok & inside).sum())
    M["door_clear"] = (clear(allS), clear(openS), float(hi[o] - lo[o]))
    if M["door_clear"][0] > 8:
        F("door_shut", 1, "%.0f units to walk through beside the shut leaf" % M["door_clear"][0])
    if M["door_clear"][1] < 4:
        F("door_open", 1, "no way through with it open (leaf %.0f wide)" % (hi[o] - lo[o]))


def points_tables(fid, f4, nv, T, F, M, swapped, esp):
    from scipy.spatial import cKDTree
    see = np.vstack([s["V"][s["T"]] for s in nv["shapes"] if len(s["T"])])
    tree = cKDTree(sample(see, 5.0))
    solid, _e, _h = split_f4(f4)
    old = cKDTree(sample(np.vstack([s["V"][s["T"]] for s in solid]), 5.0)) if solid else tree
    for name, x, y, z in T["connect"].get(fid, []):
        if re.search(r"origin|rotation|sinkmax|autoplace|vendorstall", name, re.I):
            continue
        if re.search(r"snap$|attachlight|lightbox", name, re.I):
            d, d4 = tree.query([x, y, z])[0], old.query([x, y, z])[0]
            if d > 10 and d > d4 + 4:
                F("point_air", d, "%s is %.0f units off the piece (%.0f in Fallout 4)" % (name, d, d4))
    lo, hi = see.min((0, 1)), see.max((0, 1))
    b = T["bounds"].get(fid)
    if b is None:
        F("bounds", 100, "no @bounds line in snap.txt")
    else:
        d = float(np.abs(np.r_[lo, hi] - b).max())
        if d > 2:
            F("bounds", d, "snap.txt's @bounds %.0f units off the mesh" % d)
    if esp and esp[2]:
        d = float(np.abs(np.r_[lo, hi] - np.array(esp[2])).max())
        if d > 3:
            F("bounds", d, "the record's OBND %.0f units off the mesh" % d)
    S = nv_solids(nv)
    if S:
        cl, ch = S.bounds()
        bx = T["boxes"].get(fid)
        if bx is not None:
            d = float(max(np.abs(bx[:, :3].min(0) - cl).max(), np.abs(bx[:, 3:].max(0) - ch).max()))
            if d > 2:
                F("boxes", d, "boxes.txt %.0f units off the collision" % d)
        elif not swapped:
            F("boxes", 50, "no boxes in boxes.txt")
        dp = T["drop"].get(fid)
        if dp is not None and len(dp):
            d = max(float((cl - dp.min(0)).max()), float((dp.max(0) - ch).max())) - 10
            if d > 2:
                F("dropproxy", d, "feet %.0f units outside the collision" % d)
        elif not swapped:
            F("dropproxy", 5, "no feet in dropproxy.txt")
    if esp and esp[0] == "FURN":
        bits = bin((esp[3] or 0) & 0xFFFFFF).count("1")
        if bits > len(nv["frn"]) or not bits:
            F("marker", 1, "the record turns on %d seats, the mesh has %d" % (bits, len(nv["frn"])))
        far = [m for m in nv["frn"] if not ((lo - 80 < np.array(m[1:4])) & (np.array(m[1:4]) < hi + 80)).all()]
        if far:
            F("marker", len(far), "%d seat markers far from the piece" % len(far))


def piece(job):
    r, esp = job
    fid = int(r["fid"], 16)
    out, M = [], {}

    def F(code, amount, text, sub=""):
        out.append(dict(fid=r["fid"], edid=r["edid"], code=code, sub=sub, sev=SEV[code], amount=round(float(amount), 1), text=text))
    try:
        swapped = bool(r.get("nvmesh"))
        rel = "meshes\\" + esp[1] if esp else r.get("nvmesh") or "meshes\\nvws\\%s.nif" % r["edid"].lower()
        p = Path(ARGS.data) / rel.replace("\\", "/")
        if not p.exists():
            p = next((q for q in p.parent.glob("*") if q.name.lower() == p.name.lower()), p) if p.parent.exists() else p
        M["mesh"] = rel
        if not p.exists():
            F("unread", 1, "no such mesh: %s" % rel)
            return r["fid"], r["edid"], out, M
        nv = nv_piece.read(p)
        f4 = f4_piece.cached(r["model"], ARGS.cache)
        cols = f4_havok.piece_collision(f4)
        if nv["root"] != "BSFadeNode":
            F("col_body", 1, "its root is a %s" % nv["root"])
        if not swapped:
            looks(f4, nv, F, M, r["edid"])
        surface_checks(nv, F, M, not swapped)
        moving = {b["node"] for b in nv["bodies"] if b["motion"] == 6}
        swing = None
        if r["type"] == "DOOR" and not swapped:
            swing = doors(f4, cols, nv, F, M)
            if swing:
                door_way(nv, swing, F, M, r["edid"])
        collide(f4, cols, nv, F, M, swapped, moving if swing else None)
        points_tables(fid, f4, nv, TABLES, F, M, swapped, esp)
        M["f4_seqs"] = sorted({s[0] for s in f4["seqs"]})[:8]
        M["glow"] = [(s["name"], (s["bgsm"] or {}).get("tex", {}).get("glow", "")) for s in f4["shapes"]
                     if s["bgsm"] and s["bgsm"].get("glowmap") and s["bgsm"].get("emit")][:4]
    except Exception:  # noqa: BLE001
        F("unread", 1, traceback.format_exc(limit=-2).replace("\n", " | ")[-300:])
    return r["fid"], r["edid"], out, M


def tables(d):
    t = dict(connect=collections.defaultdict(list), bounds={}, boxes=collections.defaultdict(list), drop={})
    for l in (d / "connect.txt").read_text().splitlines():
        f = l.split()
        if len(f) >= 5 and l[0] != "#":
            t["connect"][int(f[0], 16)].append((f[1], *map(float, f[2:5])))
    for l in (d / "snap.txt").read_text().splitlines():
        f = l.split()
        if len(f) == 8 and f[1] == "@bounds":
            t["bounds"][int(f[0], 16)] = np.array(f[2:], float)
    for l in (d / "boxes.txt").read_text().splitlines():
        f = l.split()
        if len(f) == 7 and l[0] != "#":
            t["boxes"][int(f[0], 16)].append(list(map(float, f[1:])))
    t["boxes"] = {k: np.array(v) for k, v in t["boxes"].items()}
    for l in (d / "dropproxy.txt").read_text().splitlines():
        f = l.split()
        if len(f) > 3 and l[0] != "#":
            t["drop"][int(f[0], 16)] = np.array(f[1:], float).reshape(-1, 3)
    return t


def main():
    global ARGS, TEX, TABLES
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("data")
    ap.add_argument("--nv-data", required=True)
    ap.add_argument("--cache", default=str(Path.home() / "nvws-build/work/f4cache"))
    ap.add_argument("--out", default="mesh_audit")
    ap.add_argument("--only")
    ap.add_argument("--all", action="store_true", help="also the pieces the build menu leaves out")
    ap.add_argument("--jobs", type=int, default=max(4, (os.cpu_count() or 8) // 2))
    ap.add_argument("--before", help="an earlier run's findings.json: its counts beside these")
    ARGS = ap.parse_args()
    t0 = time.time()
    tab = Path(ARGS.data) / "NVWorkshop"
    lines = (tab / "pieces.tsv").read_text(encoding="utf-8", errors="replace").splitlines()
    rows = [dict(zip(lines[0].split("\t"), l.split("\t"))) for l in lines[1:]]
    menu = {f.strip().upper() for l in (tab / "menu.tsv").read_text(encoding="cp1252").splitlines()[1:] for f in l.split("\t")[4].split(",")}
    rows = [r for r in rows if ARGS.all or r["fid"].upper() in menu]
    if ARGS.only:
        want = ARGS.only.lower().split(",")
        rows = [r for r in rows if r["edid"].lower() in want or r["fid"].lower() in want]
    models = esp_models(ARGS.data)
    TEX = {}
    for a in nvdata().arcs:
        base = "base" if BASE.match(a.path.name) else a.path.name
        for k in a.files:
            if k.endswith(".dds") and TEX.get(k) != "base":
                TEX[k] = base
    TABLES = tables(tab)
    found, pieces = [], {}
    jobs = sorted(((r, models.get(int(r["fid"], 16))) for r in rows), key=lambda j: -float(j[0]["tris"] or 0))
    with mp.get_context("fork" if sys.platform != "win32" else "spawn").Pool(ARGS.jobs) as pool:
        for fid, edid, out, M in pool.imap_unordered(piece, jobs, 1):
            found += out
            pieces[fid] = dict(M, edid=edid)
    found.sort(key=lambda f: (-f["sev"], f["code"], -f["amount"]))
    out = Path(ARGS.out)
    out.mkdir(parents=True, exist_ok=True)
    (out / "findings.json").write_text(json.dumps(found))
    (out / "pieces.json").write_text(json.dumps(pieces, default=lambda o: o.tolist() if hasattr(o, "tolist") else str(o)))
    (out / "findings.tsv").write_text("severity\tcode\tpiece\tedid\tamount\twhat\n" + "".join(
        "%d\t%s\t%s\t%s\t%.1f\t%s\n" % (f["sev"], f["code"] + (":" + f["sub"] if f["sub"] else ""), f["fid"], f["edid"], f["amount"], f["text"])
        for f in found))
    was = collections.Counter()
    if ARGS.before:
        seen = {(f["code"], f["sub"], f["fid"]) for f in json.loads(Path(ARGS.before).read_text())}
        was = collections.Counter((c, s) for c, s, _f in seen)
    now = collections.Counter((c, s) for c, s, _f in {(f["code"], f["sub"], f["fid"]) for f in found})
    L = ["mesh_audit: %d pieces, %d with nothing found, %.0f s" % (len(pieces), len(set(pieces) - {f["fid"] for f in found}), time.time() - t0)]
    for k in sorted(set(now) | set(was), key=lambda k: (-SEV[k[0]], k)):
        L.append("  %d  %-26s %4d pieces%s" % (SEV[k[0]], k[0] + (":" + k[1] if k[1] else ""), now[k], "   (before: %d)" % was[k] if ARGS.before else ""))
    (out / "summary.txt").write_text("\n".join(L) + "\n")
    print("\n".join(L))
    n = sum(f["code"] == "unread" for f in found)
    if n:  # (24 Dec: 427 pieces unread by a slip in here read as "nothing found" in every other row)
        sys.exit("mesh_audit: %d pieces were NOT read: the counts above say nothing of them (%s)" % (n, next(f["text"] for f in found if f["code"] == "unread")[:300]))


ARGS = TEX = TABLES = None
if __name__ == "__main__":
    main()
