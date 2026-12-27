#!/usr/bin/env python3
"""icons.py GAME_DATA [--jobs N] [--only EDID,...] [--force] [--sheet OUT.png [--sheet-count 30]]: the build menu's
thumbnails, one per buildable piece, as Fallout 4's workshop strip shows them: the piece's own 3D model centred, seen
three-quarter from the front and above, lit, on a transparent background (12 Dec).

Pieces: GAME_DATA/NVWorkshop/pieces.tsv (the converter's manifest, meshes\\nvws\\<edid>.nif) and the 2 turrets
(turrets_esp.TURRETS, their creature mesh in meshes\\creatures\\sentryturret\\, New Vegas's own sentry from the BSA).
Output: GAME_DATA/textures/nvws/icons/<edid>.dds, 128x128 DXT5 (straight alpha, full mip chain), and
GAME_DATA/NVWorkshop/icons.txt, one line per icon: <fid, 6 hex> <edid> textures\\nvws\\icons\\<edid>.dds.
The images are game-derived (never in git); firstrun/build.py runs this after the converter's outputs.

The renderer is this file's own: pyffi reads the NIF (as nifcheck.py does), numpy rasterises at 4x and averages down.
  - every NiTriShape / NiTriStrips not hidden, in its world transform (skinned shapes in their bind pose); editor
    markers skipped, unless the piece is nothing but markers (F4's attack markers, the spline end: none in the menu)
  - the shader's diffuse map (loose file in GAME_DATA first, then the BSAs, as the game looks), bilinear from the mip
    level whose texels match the pixels; vertex colours multiply it
  - NiAlphaProperty: alpha test at its threshold, drawn after the opaque shapes and winding a depth tie (the game's
    less-or-equal: a painting's quad lies on its canvas); alpha blend composited back to front over the rest
  - back faces culled unless a NiStencilProperty draws both sides
  - smooth vertex normals; a key light from the camera's upper left, a fill from its right, ambient
  - the camera looks at the piece's front (pieces() and view(): -Y, or +Y for seats, beds, turrets and pieces whose
    +Y side shows clearly more) from YAW degrees round to the piece's left and PITCH degrees above (a steeper side
    view where that fills the square clearly better: stairs); the projected outline is fitted inside the square with a margin,
    so nothing is cut off whatever the piece's shape
Cache: each icon is keyed by this file's RENDER_VERSION, the NIF's bytes and its textures' bytes; a key already
rendered (in ~/nvws-icons, any lab's run) is copied, not drawn again; entries no run used for
--prune-days (14) are deleted. Runs at nice 19 (the creator's
game shares a test machine).

Runs with the modlab venv's python and pyffi from the niftools add-on (firstrun/build.py sets PYTHONPATH).
"""
import argparse
import hashlib
import io
import math
import os
import re
import shutil
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "f4conv"))
import crew  # noqa: E402
import nv_own  # noqa: E402
import dds  # noqa: E402  (the shared writer: DXT5 with a full mip chain)

RENDER_VERSION = "6"
SIZE, SS = 128, 4          # icon size; supersampling
YAW, PITCH = 35.0, 28.0    # degrees: right of the front, above it
MARGIN = 0.06              # share of the side kept clear round the outline
CACHE = Path(os.environ.get("NVWS_ICON_CACHE", str(Path.home() / "nvws-icons")))  # D9: the builder's
TEX_RE = re.compile(rb"textures\\[ -~]+?\.dds", re.I)


def pieces(data):
    """(fid, edid, mesh path in Data, front: +1 a seat, bed or turret, which face +Y; 0 a building part (F4 model under
    Architecture\\), shown from -Y, its outside; -1 anything else, -Y unless view() finds +Y the front) for every
    buildable piece. Bethesda's artists build most pieces facing -Y (the modelling tools' front view: the garage
    cabinet's shelves, every sign, flag and painting); a seat or bed faces +Y, the way its user sits or lies (an actor
    faces +Y), and so does a turret (a creature). view() checks the -Y ones against what each side shows."""
    out = []
    tsv = data / "NVWorkshop" / "pieces.tsv"
    if not tsv.is_file():
        raise SystemExit("5c. icons: no %s (the converter's outputs aren't in this Data)" % tsv)
    rows = tsv.read_text().splitlines()
    head = rows[0].split("\t")
    for r in rows[1:]:
        c = dict(zip(head, r.split("\t")))
        front = 1 if c.get("use") in ("sit", "sleep") else 0 if c["model"].lower().startswith("architecture\\") else -1
        mesh = c.get("nvmesh") or "meshes\\nvws\\%s.nif" % c["edid"].lower()  # nv_swap.py: New Vegas's own mesh
        out.append((c["fid"], c["edid"], mesh, front))
    try:
        import turrets_esp
        for t in turrets_esp.TURRETS:
            out.append(("%06X" % turrets_esp.low(t), t[0], turrets_esp.SKEL_DIR + turrets_esp.mesh_name(t), 1))
    except ImportError:
        print("icons: no turrets_esp.py beside this file: the turrets get no icons")
    return out


class Files:
    """our own files and New Vegas's, read once each (a player's texture pack is in the game, not on our icons)"""

    def __init__(self, data):
        self.d = nv_own.Data(data)
        self.memo = {}

    def read(self, name):
        k = name.lower().replace("/", "\\")
        if k not in self.memo:
            try:
                self.memo[k] = self.d.read(k)
            except (FileNotFoundError, KeyError):
                self.memo[k] = None
        return self.memo[k]


def key(files, mesh, front):
    nif = files.read(mesh)
    if nif is None:
        return None
    h = hashlib.sha1(("icons %s %d %d %g %g %g %d\n" % (RENDER_VERSION, SIZE, SS, YAW, PITCH, MARGIN, front)).encode())
    h.update(nif)
    for t in sorted(set(m.group(0).lower() for m in TEX_RE.finditer(nif))):
        b = files.read(t.decode("cp1252"))
        h.update(t + b"\0" + (hashlib.sha1(b).digest() if b else b"-"))
    return h.hexdigest()


# --- textures ---------------------------------------------------------------------------------------------------------

def dds_levels(b):
    """every mip level of a DXT1/3/5 (or plain) DDS as HxWx4 uint8"""
    h, w = struct.unpack_from("<II", b, 12)
    n = max(1, struct.unpack_from("<I", b, 28)[0])
    fcc = b[84:88]
    if fcc not in (b"DXT1", b"DXT3", b"DXT5"):
        return [dds.load(b)]
    bs = 8 if fcc == b"DXT1" else 16
    out, o = [], 128
    for k in range(n):
        lw, lh = max(1, w >> k), max(1, h >> k)
        size = max(1, (lw + 3) // 4) * max(1, (lh + 3) // 4) * bs
        if o + size > len(b):
            break
        head = bytearray(b[:128])
        struct.pack_into("<II", head, 12, lh, lw)
        struct.pack_into("<I", head, 28, 1)
        out.append(np.asarray(Image.open(io.BytesIO(bytes(head) + b[o:o + size])).convert("RGBA")).astype(np.float32))
        o += size
    return out


def bilinear(t, uv):
    h, w = t.shape[:2]
    x = np.mod(uv[..., 0], 1) * w - 0.5
    y = np.mod(uv[..., 1], 1) * h - 0.5
    x0 = np.floor(x).astype(int)
    y0 = np.floor(y).astype(int)
    fx = (x - x0)[..., None]
    fy = (y - y0)[..., None]
    x0 %= w
    y0 %= h
    x1 = (x0 + 1) % w
    y1 = (y0 + 1) % h
    return (t[y0, x0] * (1 - fx) * (1 - fy) + t[y0, x1] * fx * (1 - fy) + t[y1, x0] * (1 - fx) * fy
            + t[y1, x1] * fx * fy)


GREY = [np.full((4, 4, 4), 170, np.float32)]


# --- the NIF ----------------------------------------------------------------------------------------------------------

def shapes(nif_bytes, files, texcache, markers=False):
    """the drawn shapes; editor markers only when the piece is nothing else (F4's attack markers, the spline end)"""
    from pyffi.formats.nif import NifFormat
    d = NifFormat.Data()
    d.read(io.BytesIO(nif_bytes))
    out = []
    for root in d.roots:
        for b in root.tree():
            if not isinstance(b, (NifFormat.NiTriShape, NifFormat.NiTriStrips)) or b.data is None:
                continue
            if b.flags & 1 and not markers or (b"marker" in (b.name or b"").lower()) != markers:
                continue
            ap = st = None
            tex = None
            for q in b.get_properties():
                if isinstance(q, NifFormat.NiAlphaProperty):
                    ap = q
                elif isinstance(q, NifFormat.NiStencilProperty):
                    st = q
                elif isinstance(q, NifFormat.BSShaderPPLightingProperty) and q.texture_set:
                    tex = q.texture_set.textures[0]
                elif isinstance(q, NifFormat.BSShaderNoLightingProperty):
                    tex = q.file_name
                elif isinstance(q, NifFormat.NiTexturingProperty) and q.has_base_texture and q.base_texture.source:
                    tex = q.base_texture.source.file_name
            dt = b.data
            if dt.num_vertices == 0:
                continue
            if b.skin_instance:
                V, N = b.get_skin_deformation()
                V = np.array([[v.x, v.y, v.z] for v in V], float)
                N = np.array([[v.x, v.y, v.z] for v in N], float) if N else None
                M = np.eye(4)
            else:
                V = np.array([[v.x, v.y, v.z] for v in dt.vertices], float)
                N = np.array([[v.x, v.y, v.z] for v in dt.normals], float) if dt.has_normals else None
                M = np.array(b.get_transform(root).as_list(), float)  # row vectors: v' = v @ M
            V = V @ M[:3, :3] + M[3, :3]
            if N is not None and len(N) == len(V):
                N = N @ M[:3, :3]
                N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
            else:
                N = None
            T = np.array(dt.get_triangles() if isinstance(b, NifFormat.NiTriStrips)
                         else [[t.v_1, t.v_2, t.v_3] for t in dt.triangles], int).reshape(-1, 3)
            T = T[(T < len(V)).all(1)]
            if not len(T):
                continue
            UV = np.array([[t.u, t.v] for t in dt.uv_sets[0]], float) if len(dt.uv_sets) else np.zeros((len(V), 2))
            if len(UV) != len(V):
                UV = np.zeros((len(V), 2))
            C = (np.array([[c.r, c.g, c.b, c.a] for c in dt.vertex_colors], float)
                 if dt.has_vertex_colors and len(dt.vertex_colors) == len(V) else None)
            name = tex.decode("cp1252", "replace").strip() if tex else ""
            if name and not name.lower().startswith("textures\\"):
                name = "textures\\" + name
            if name not in texcache:
                raw = files.read(name) if name else None
                try:
                    texcache[name] = dds_levels(raw) if raw else GREY
                except Exception:
                    texcache[name] = GREY
            flags = ap.flags if ap is not None else 0
            out.append(dict(V=V, N=N, UV=UV, T=T, C=C, lv=texcache[name], two=st is not None and st.draw_mode != 1,
                            test=(ap.threshold if flags & 0x200 else None), blend=bool(flags & 1) and not flags & 0x200,
                            tex=name))
    return out


# --- the render -------------------------------------------------------------------------------------------------------

def camera(parts, yaw, ss=SS):
    V = np.vstack([p["V"] for p in parts])
    lo, hi = V.min(0), V.max(0)
    c = (lo + hi) / 2
    rad = max(np.linalg.norm(hi - lo) / 2, 1.0)
    y, p = math.radians(yaw), math.radians(PITCH)
    fwd = np.array([-math.cos(p) * math.sin(y), -math.cos(p) * math.cos(y), -math.sin(p)])  # yaw 0: from +Y, above
    eye = c - fwd * rad * 4.0
    right = np.cross(fwd, [0, 0, 1.0])
    right /= np.linalg.norm(right)
    up = np.cross(right, fwd)
    q = V - eye
    z = q @ fwd
    x, yy = (q @ right) / z, (q @ up) / z
    S = SIZE * ss
    span = max(x.max() - x.min(), yy.max() - yy.min(), 1e-6)
    f = S * (1 - 2 * MARGIN) / span
    cx, cy = (x.max() + x.min()) / 2, (yy.max() + yy.min()) / 2
    key = -0.45 * right + 0.55 * up - 0.7 * fwd
    fill = 0.8 * right + 0.1 * up - 0.6 * fwd
    return dict(eye=eye, fwd=fwd, right=right, up=up, f=f, cx=cx, cy=cy, S=S,
                key=key / np.linalg.norm(key), fill=fill / np.linalg.norm(fill))


def render(parts, yaw, ss=SS, ids=False):
    """premultiplied colour and coverage at SIZE*ss; with ids, also each pixel's triangle (-1: none) instead"""
    cam = camera(parts, yaw, ss)
    S, f = cam["S"], cam["f"]
    rgb = np.zeros((S, S, 3), np.float32)   # premultiplied
    alpha = np.zeros((S, S), np.float32)
    zb = np.full((S, S), np.inf, np.float32)
    cam["ids"] = np.full((S, S), -1, np.int64) if ids else None
    base = 0
    for prt in parts:
        prt["base"] = base
        base += len(prt["T"])
    later = []
    for pi, prt in enumerate(parts):
        q = prt["V"] - cam["eye"]
        z = q @ cam["fwd"]
        prt["P"] = np.stack([S / 2 + f * ((q @ cam["right"]) / z - cam["cx"]),
                             S / 2 - f * ((q @ cam["up"]) / z - cam["cy"]), z], -1)
    # the game's order: opaque, then alpha-tested (depth test less-or-equal: a painting quad on its canvas shows),
    # then blended back to front
    for test in (False, True):
        for prt in parts:
            if not prt["blend"] and (prt["test"] is not None) == test:
                for ti in range(len(prt["T"])):
                    tri(prt, ti, cam, rgb, alpha, zb, False)
    for pi, prt in enumerate(parts):
        if prt["blend"]:
            later += [(prt["P"][prt["T"][ti], 2].mean(), pi, ti) for ti in range(len(prt["T"]))]
    for _, pi, ti in sorted(later, reverse=True):
        tri(parts[pi], ti, cam, rgb, alpha, zb, True)
    return (rgb, alpha, cam["ids"]) if ids else (rgb, alpha)


def detail(rgb, alpha):
    """how busy a render is: the mean luminance step between neighbouring covered pixels"""
    m = alpha > 0.99
    lum = rgb.mean(2)
    g = np.abs(np.diff(lum, axis=1))[:-1, :] + np.abs(np.diff(lum, axis=0))[:, :-1]
    mm = m[:-1, :-1] & m[1:, :-1] & m[:-1, 1:]
    return float(g[mm].mean()) if mm.sum() >= 20 else 0.0


def view(parts, front):
    """the yaw to draw from (12 Dec, checked by eye on all 578).
    Side: front +1 (a seat, bed or turret) +Y; 0 (a building part: its outside) -Y; -1 -Y, unless the +Y side is
    clearly busier AND shows more triangles (a magazine rack's or a shelf's front, a trophy's head, a jukebox's dial,
    against a plain back panel). Either alone misleads: a painting's back has more triangles than its 2-triangle
    picture, and a shack wall's inner frame is busier than its sheet metal outside, hence the building parts' rule.
    Angle: three-quarter, unless that covers under 1/8 of the square and a steeper view (70 degrees round, or the
    other three-quarter) covers twice as much: stairs seen end-on are a thin strip."""
    def base(fr):
        return YAW if fr > 0 else YAW + 180
    side = 1 if front > 0 else -1
    if front < 0:
        r = {fr: render(parts, base(fr), 1, True) for fr in (-1, 1)}
        seen = {fr: len(np.unique(r[fr][2][r[fr][2] >= 0])) for fr in r}
        busy = {fr: detail(r[fr][0], r[fr][1]) for fr in r}
        if busy[1] > 1.3 * busy[-1] and seen[1] > seen[-1]:
            side = 1
    b = base(side)
    cover = {yw: render(parts, yw, 1)[1].mean() for yw in (b, b - 2 * YAW, b + YAW, b - 3 * YAW)}
    best = max(cover, key=cover.get)
    return best if cover[b] < 0.125 and cover[best] > 2 * cover[b] else b


def tri(prt, ti, cam, rgb, alpha, zb, blend):
    S = cam["S"]
    idx = prt["T"][ti]
    a, b, c = prt["P"][idx]
    if min(a[2], b[2], c[2]) <= 1e-3:
        return
    area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    if area == 0 or (area > 0 and not prt["two"]):
        return
    x0, x1 = int(max(0, math.floor(min(a[0], b[0], c[0])))), int(min(S - 1, math.ceil(max(a[0], b[0], c[0]))))
    y0, y1 = int(max(0, math.floor(min(a[1], b[1], c[1])))), int(min(S - 1, math.ceil(max(a[1], b[1], c[1]))))
    if x1 < x0 or y1 < y0:
        return
    xs, ys = np.meshgrid(np.arange(x0, x1 + 1) + .5, np.arange(y0, y1 + 1) + .5)
    w0 = ((b[0] - xs) * (c[1] - ys) - (b[1] - ys) * (c[0] - xs)) / area
    w1 = ((c[0] - xs) * (a[1] - ys) - (c[1] - ys) * (a[0] - xs)) / area
    w2 = 1 - w0 - w1
    m = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
    if not m.any():
        return
    iz = w0 / a[2] + w1 / b[2] + w2 / c[2]  # perspective-correct: 1/z is linear on screen, z is not
    zz = 1 / np.maximum(iz, 1e-12)
    sub = zb[y0:y1 + 1, x0:x1 + 1]
    m &= zz < sub + (0.05 if prt["test"] is not None else 0)  # (units: coplanar decals on tested shapes)
    if not m.any():
        return
    w0, w1, w2 = w0[m] / a[2] * zz[m], w1[m] / b[2] * zz[m], w2[m] / c[2] * zz[m]
    UV = prt["UV"][idx]
    uv = w0[:, None] * UV[0] + w1[:, None] * UV[1] + w2[:, None] * UV[2]
    lv = prt["lv"]
    U = UV * [lv[0].shape[1], lv[0].shape[0]]
    ta = abs((U[1, 0] - U[0, 0]) * (U[2, 1] - U[0, 1]) - (U[2, 0] - U[0, 0]) * (U[1, 1] - U[0, 1])) / 2
    k = int(np.clip(round(0.5 * math.log2(max(ta, 1e-9) / max(abs(area) / 2, 1e-9))), 0, len(lv) - 1))
    col = bilinear(lv[k], uv)
    if prt["C"] is not None:
        C = prt["C"][idx]
        col = col * (w0[:, None] * C[0] + w1[:, None] * C[1] + w2[:, None] * C[2])
    Wv = prt["V"][idx]
    fn = np.cross(Wv[1] - Wv[0], Wv[2] - Wv[0])
    fn = fn / max(np.linalg.norm(fn), 1e-9)
    if prt["N"] is not None:
        Nv = prt["N"][idx]
        n = w0[:, None] * Nv[0] + w1[:, None] * Nv[1] + w2[:, None] * Nv[2]
        n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    else:
        n = np.tile(fn, (len(w0), 1))
    if fn @ cam["fwd"] > 0:  # a back face drawn (two-sided): light its side
        n = -n
    shade = (0.36 + 0.66 * np.clip(n @ cam["key"], 0, 1) + 0.22 * np.clip(n @ cam["fill"], 0, 1))[:, None]
    a_ = col[:, 3] / 255.0
    if prt["test"] is not None:
        keep = col[:, 3] > prt["test"]
        if not keep.any():
            return
        ys_, xs_ = np.nonzero(m)
        m2 = np.zeros_like(m)
        m2[ys_[keep], xs_[keep]] = True
        m, col, shade, a_ = m2, col[keep], shade[keep], a_[keep]
    c3 = np.clip(col[:, :3] / 255.0 * shade, 0, 1)
    rs, al = rgb[y0:y1 + 1, x0:x1 + 1], alpha[y0:y1 + 1, x0:x1 + 1]
    if blend:
        a_ = np.clip(a_, 0, 1)[:, None]
        rs[m] = c3 * a_ + rs[m] * (1 - a_)
        al[m] = a_[:, 0] + al[m] * (1 - a_[:, 0])
    else:
        sub[m] = zz[m]
        rs[m] = c3
        al[m] = 1.0
        if cam["ids"] is not None:
            cam["ids"][y0:y1 + 1, x0:x1 + 1][m] = prt["base"] + ti


def finish(rgb, alpha):
    """4x down (premultiplied average), straight alpha, the colour bled into clear texels (no dark fringe)"""
    n = SIZE
    rgb = rgb.reshape(n, SS, n, SS, 3).mean((1, 3))
    a = alpha.reshape(n, SS, n, SS).mean((1, 3))
    col = np.where(a[..., None] > 0, rgb / np.maximum(a[..., None], 1e-6), 0)
    have = a > 0
    for _ in range(8):  # bleed the edge colour outward
        if have.all():
            break
        acc = np.zeros_like(col)
        cnt = np.zeros(a.shape)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            h2 = np.roll(have, (dy, dx), (0, 1))
            acc += np.roll(col, (dy, dx), (0, 1)) * h2[..., None]
            cnt += h2
        new = ~have & (cnt > 0)
        col[new] = acc[new] / cnt[new][:, None]
        have |= new
    return np.dstack([col * 255, a * 255]).round().clip(0, 255).astype(np.uint8)


# --- the run ----------------------------------------------------------------------------------------------------------

_W = {}


def _init(data):
    try:
        os.nice(19)
    except (OSError, AttributeError):  # Windows has no nice (D9's exe)
        pass
    _W["files"] = Files(data)
    _W["tex"] = {}


def draw(job):
    fid, edid, mesh, front, k, out = job
    files = _W["files"]
    try:
        parts = shapes(files.read(mesh), files, _W["tex"]) or shapes(files.read(mesh), files, _W["tex"], True)
        if not parts:
            return edid, "no shapes in %s" % mesh, None
        yaw = view(parts, front)
        rgba = finish(*render(parts, yaw))
        if not (rgba[..., 3] > 0).any():
            return edid, "empty render", yaw
        tmp = CACHE / ("%s.%d.tmp" % (k, os.getpid()))
        Image.fromarray(rgba).save(tmp, "PNG")
        os.replace(tmp, CACHE / (k + ".png"))
        dds.save(rgba, tmp, "DXT5")
        os.replace(tmp, CACHE / (k + ".dds"))  # last: the .dds is what says the key is drawn
        if len(_W["tex"]) > 64:
            _W["tex"].clear()
        return edid, None, (yaw - (YAW if front > 0 else YAW + 180) + 180) % 360 - 180
    except Exception as e:  # one bad piece doesn't stop the rest
        return edid, "%s: %s" % (type(e).__name__, str(e)[:160]), None


def sheet(items, out, count):
    """a contact sheet of `count` icons, evenly through the list, on a checkerboard (to see the alpha), named"""
    pick = items if len(items) <= count else [items[round(i * (len(items) - 1) / (count - 1))] for i in range(count)]
    cols = 6
    cell = SIZE + 8
    rows = -(-len(pick) // cols)
    im = Image.new("RGB", (cols * cell, rows * (cell + 14)), (40, 40, 40))
    dr = ImageDraw.Draw(im)
    ck = np.indices((SIZE, SIZE)).sum(0) // 8 % 2
    board = Image.fromarray(np.where(ck[..., None], 150, 105).repeat(3, 2).astype(np.uint8))
    for i, (edid, png) in enumerate(pick):
        x, y = i % cols * cell + 4, i // cols * (cell + 14) + 4
        icon = Image.open(png).convert("RGBA")
        bg = board.copy()
        bg.paste(icon, (0, 0), icon)
        im.paste(bg, (x, y))
        dr.text((x, y + SIZE + 2), edid[:22], fill=(230, 230, 230))
    im.save(out)
    print("sheet: %d icons -> %s" % (len(pick), out))


def drawn(p):
    """a whole icon there (a PC that lost its power can leave an empty one): DXT5, every mip"""
    return p.is_file() and p.stat().st_size == 128 + sum(((SIZE >> i) + 3 >> 2) ** 2 * 16 for i in range(SIZE.bit_length()))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("data", type=Path)
    ap.add_argument("--jobs", type=int, default=4)
    ap.add_argument("--only", default="")
    ap.add_argument("--force", action="store_true", help="draw again even if the cache has the key")
    ap.add_argument("--sheet", type=Path)
    ap.add_argument("--sheet-count", type=int, default=30)
    ap.add_argument("--prune-days", type=float, default=14,
                    help="cache entries no run has used for this many days are deleted (other labs' too)")
    a = ap.parse_args()
    data = a.data
    CACHE.mkdir(parents=True, exist_ok=True)
    out = data / "textures" / "nvws" / "icons"
    out.mkdir(parents=True, exist_ok=True)
    try:
        os.nice(10)
    except (OSError, AttributeError):  # Windows has no nice (D9's exe)
        pass
    files = Files(data)
    only = set(x.lower() for x in a.only.split(",") if x)
    todo, have, missing, drawing = [], [], [], set()
    for fid, edid, mesh, front in pieces(data):
        if only and edid.lower() not in only:
            continue
        k = key(files, mesh, front)
        if k is None:
            missing.append((edid, mesh))
            continue
        have.append((fid, edid, k))
        if (a.force or not drawn(CACHE / (k + ".dds"))) and k not in drawing:
            drawing.add(k)  # pieces with the same mesh and textures share a key: drawn once
            todo.append((fid, edid, mesh, front, k, out))
    failed = {}
    if todo:
        with crew.pool(max(1, a.jobs), _init, (data,)) as pool:
            for i, (edid, err, turn) in enumerate(pool.imap_unordered(draw, todo, chunksize=2), 1):
                if turn:  # drawn from another side or angle than the default (view())
                    print("icons: %s: view turned %+d degrees" % (edid, turn))
                if err:
                    failed[edid] = err
                    print("icons: %s: %s" % (edid, err))
                if i % 50 == 0:
                    print("icons: %d/%d drawn" % (i, len(todo)), flush=True)
    lines, done = [], []
    for fid, edid, k in have:
        src = CACHE / (k + ".dds")
        if not drawn(src):
            continue
        dst = out / (edid + ".dds")
        if not dst.is_file() or dst.read_bytes() != src.read_bytes():
            shutil.copyfile(src, dst)
        lines.append("%s %s textures\\nvws\\icons\\%s.dds" % (fid, edid, edid))
        for x in (src, CACHE / (k + ".png")):
            if x.is_file():
                os.utime(x)  # used: kept by the prune below
        done.append((edid, CACHE / (k + ".png")))
    if not only:
        (data / "NVWorkshop").mkdir(exist_ok=True)
        (data / "NVWorkshop" / "icons.txt").write_text(
            "# NVWorkshop build menu icons: tools/icons.py (game-derived: never in git)\n" + "\n".join(lines) + "\n")
    if not only:
        import time
        old = time.time() - a.prune_days * 86400
        for x in CACHE.iterdir():
            if x.stat().st_mtime < old:
                x.unlink()
    for edid, mesh in missing:
        print("icons: %s: no mesh %s" % (edid, mesh))
    if a.sheet:
        sheet(done, a.sheet, a.sheet_count)
    print("5c. icons: %d in textures\\nvws\\icons (%d drawn now, %d failed, %d without a mesh)"
          % (len(done), len(todo) - len(failed), len(failed), len(missing)))


if __name__ == "__main__":
    main()
