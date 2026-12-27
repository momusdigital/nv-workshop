#!/usr/bin/env python3
"""convert_all.py GAME_DATA PIECES_DIR [--only EDID,...] [--limit N]: phase 1, step 1. Converts every Fallout 4 workshop
piece in PIECES_DIR (the *.json index made on a build machine, ~/nvws/pieces: edid, type, model, recipe, connect_points) into a
New Vegas static and writes, into GAME_DATA only:
  meshes\\nvws\\<edid>.nif, textures\\nvws\\*, NVWorkshop.esp (one record per piece, form IDs 0x800 + n: a STAT, or
  for furniture a FURN or ACTI),
  NVWorkshop\\snap.txt (connect points and model bounds for the plugin's snapping and footprint),
  NVWorkshop\\connect.txt (every connect point read from the F4 nif: position, full rotation; P-WS-Snap is the power
  wire's attach point),
  NVWorkshop\\pieces.tsv (the manifest: form ID, edid, F4 type, model, recipe, collision kind and size, status).
Runs with the shared converter (f4conv; see spike2_convert.py, whose texture, stair and
collision code it reuses). Nothing it writes goes in git (game-derived).

What it adds to spike 2's three pieces:
- Collision for any shape: the mesh's surface sampled into 8-unit voxels, merged into boxes, each box shrunk to the
  surface points inside it (a doorway stays open, a floor's top stays exact). Coarser voxels if there would be more
  than 48 boxes. Stairs (by name) keep spike 2's 45-degree ramp. Layer 2 on every piece (spike 1).
- Textures: F4's greyscale-to-palette baked; colour graded part of the way towards New Vegas's own architecture
  textures (Lab mean and spread, dds.grade, as the power armor station did); two-sided materials drawn from both sides.
- Cutouts and decals (10 Dec): where F4 alpha-tests or blends (the BGSM's alpha test / blend, else the shape's
  NiAlphaProperty) and the colour map has alpha, the shape gets New Vegas's NiAlphaProperty (4844 with F4's threshold,
  4333 for a blended decal) and the shader's alpha-texture flag; alpha-tested colour maps get mips that keep their
  coverage. Refraction effect shapes (a normal map as colour, no material) are left out.
- Markers (10 Dec): F4's EditorMarker shapes are left out. A piece whose model is an F4 marker (Markers\\..., the
  wire's spline end marker) is written as New Vegas writes its markers: EditorMarker shapes, the no-lighting shader,
  BSXFlags 0x20, no collision, so the game hides it. DROP_NODES leaves out a subtree (the teleporter's broken model).
- Furniture (11 Dec): F4's seats and beds (FURN with sit or sleep keywords: 40 seats, 6 beds) become New Vegas FURN
  records with BSFurnitureMarker markers in their nifs, computed from F4's own seat data (the FURN record's SNAM; see
  the furniture section below). F4's weapons and chemistry workbenches become clones of New Vegas's WorkBench activator
  and its cooking stations clones of New Vegas's crafting campfire (their scripts open New Vegas's crafting menu).
  pieces.tsv says which: columns nvtype (STAT, FURN, ACTI), use (sit, sleep, workbench, campfire) and markers.
- Material swaps (11 Dec): a piece whose F4 record names a material swap (MODS -> MSWP: 90 pieces, e.g. the wall flags,
  every framed painting, the dirty and weathered furniture, the painted doors) gets the swapped materials' textures
  in its own nif; a swap's colour remap index picks the palette row (the windmill). See f4_swaps.
- Junk walls (11 Dec): F4 gives them no snap points; the converter adds P-JunkWall end points (junk_points) so they
  chain end to end.
- Hidden pieces (11 Dec): pieces.tsv's hide column gives the reason a converted piece is not for New Vegas's build
  menu (the 24 VR simulator attack markers; the Institute, Railroad and Minutemen flags). Set at --merge (HIDE).
- Every other F4 record type (containers, lights, doors, vendor stalls, guard posts...) becomes a STAT for now: build
  mode places and scraps them; their own behaviour is later work, kept in the manifest's type column.
"""
import atexit
import json
import os
import re
import shutil
import tempfile
import struct
import sys
import traceback
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import spike2_convert as s2  # noqa: E402
from spike2_convert import bgsm, dds, esp, fnvnif, nv_own  # noqa: E402
import spike2_convert as _s2  # noqa: E402
import crew  # noqa: E402
import components_esp  # noqa: E402  (the mod's own components: Wood Scrap, Cloth Scrap, Concrete, Plastic Scrap)
try:
    import settlers_esp  # noqa: E402  (the settler faction and the 264 settler NPC_ records, 0xF200.. and 0xF600..)
except ImportError:
    settlers_esp = None
try:
    import greeting_esp  # noqa: E402  (the settlers' greeting quest, 0xF300..)
except ImportError:
    greeting_esp = None
try:
    import turrets_esp  # noqa: E402  (F4's workshop turrets as New Vegas turret creatures, 0xD000..)
except ImportError:
    turrets_esp = None
import types as _types  # noqa: E402
import door_nif  # noqa: E402  (13 Dec: F4's doors and gates as New Vegas doors that open)

# The shared reader (f4conv/f4nif.py) takes BSTriShape and BSSubIndexTriShape only; about 30 workshop pieces (fences,
# benches, the toilet) are BSMeshLODTriShape, a BSTriShape with LOD triangle counts. A private copy of the reader with
# that name added, so the shared file other labs use stays as it is.
f4nif = _types.ModuleType("nvws_f4nif")
f4nif.__file__ = _s2.f4nif.__file__
_src = Path(_s2.f4nif.__file__).read_text()
# Also in the private copy:
# - a shape with no vertex data is skipped: a particle system's mesh emitter keeps its points in a BSPositionData block,
#   not in the shape (the water pump's EmitDustRing001, 58 points, none in the shape: the reader failed on the empty
#   array and the whole pump was lost, 9 Dec);
# - each shape's NiAlphaProperty (flags, threshold) is kept, for shapes with no BGSM material;
# - each shape's node path (its ancestors' names, nearest first), to leave out a subtree (DROP_NODES).
_patches = [
    ('("BSSubIndexTriShape", "BSTriShape")', '("BSSubIndexTriShape", "BSTriShape", "BSMeshLODTriShape")'),
    ("        vd = b.vertex_data\n",
     "        vd = b.vertex_data\n        if vd is None or not len(vd):\n            continue\n"),
    ("        shapes.append(s)\n",
     "        ap = getattr(b, 'alpha_property', None)\n"
     "        s.alpha_flags, s.alpha_threshold = (int(ap.flags), int(ap.threshold)) if ap is not None else (None, None)\n"
     "        s.path, _p = [], parents.get(id(b))\n"
     "        while _p is not None:\n"
     "            s.path.append(_str(_p.name))\n"
     "            _p = parents.get(id(_p))\n"
     "        shapes.append(s)\n"),
]
for _a, _b in _patches:
    assert _src.count(_a) == 1, _a
    _src = _src.replace(_a, _b)
exec(compile(_src, _s2.f4nif.__file__, "exec"), f4nif.__dict__)

STAIR_WORDS = ("stair", "steps", "ramp")
# F4 pieces left out on purpose (manifest status "skipped: ...")
SKIP = {}
# Subtrees left out of a piece (node name: why). The teleporter's beam emitter holds its intact and its broken model
# one inside the other (F4 shows the broken one, under TeleportDark, by animation after the teleport); drawn together
# they overlapped, so it was skipped until 10 Dec. The workshop builds it intact.
DROP_NODES = {
    "mq206beamemitter": {"TeleportDark": "the broken model, shown by F4's animation after the teleport"},
}
MAX_BOXES = 48
GRADE_STRENGTH = (0.45, 0.5, 0.5)  # L, a, b: part of the way, F4's detail and variety kept
FORM_BASE = 0x800


# The look to grade towards: New Vegas's architecture diffuse textures' mean and spread in Lab (L, a, b), over 42 of them, the DLCs'
# too. Numbers, not measured at the player's: without the DLCs they came out half a step browner, and 16 surfaces changed from metal to wood.
NV_TARGET = (np.array([35.182443448532595, 2.0473616607290417, 8.957975486843745]),
             np.array([13.050182257715024, 3.7230648366603702, 5.227789693344394]))


def material(f4, shape, m=None):
    """(BGSM dict or None, two-sided, alpha mode). The alpha mode is (test, blend, threshold, src, dst, decal) from the
    BGSM, else from the shape's own NiAlphaProperty, else None (opaque). m: a material to use instead of the shape's
    own (a material swap)."""
    m = m or shape.material or ""
    am = None
    f = getattr(shape, "alpha_flags", None)
    if f is not None:  # NiAlphaProperty flags: bit 0 blend, 1-4 source, 5-8 destination, 9 test (bits 10-12 its function)
        am = (bool(f & 0x200), bool(f & 1), shape.alpha_threshold, (f >> 1) & 15, (f >> 5) & 15, False)
    if not m.lower().endswith(".bgsm"):
        return None, False, am
    try:
        raw = f4.read("Materials\\" + m.replace("/", "\\").split("aterials\\", 1)[-1])
        mat = bgsm.read(raw)
    except Exception as x:
        print("  material %s: %s" % (m, x))
        return None, False, am
    # BGSM: magic, version, tile flags, UV offset and scale, alpha (28), blend mode (32) + source and destination (33,
    # 37: the NiAlphaProperty enums), alpha test ref (41), alpha test (42), then ZBufferWrite, ZBufferTest, SSR,
    # wetness SSR, Decal (47), TwoSided (48). F4 takes these from the material (they agree with the NIF's
    # NiAlphaProperty on all but 3 of the 571 pieces' shapes).
    two = raw[48] != 0
    src, dst = struct.unpack_from("<II", raw, 33)
    am = (raw[42] != 0, raw[32] != 0, raw[41], src & 15, dst & 15, raw[47] != 0)
    return mat, two, am


def nv_alpha(shape, am):
    """New Vegas's way of drawing a cutout or a see-through decal, on a shape add_part made: a NiAlphaProperty (test
    GREATER than F4's threshold, and/or blending with F4's factors: 4844 for a cutout, 4333 for a blended decal, as New
    Vegas's own meshes have them) and the shader's alpha-texture flag; a decal also gets New Vegas's two decal flags
    (its decal overlays, e.g. nv_prospectorsaloon.nif, have both). Without the property New Vegas draws the texture
    opaque: the fence wire, the leaves and the shack walls' gaps came out as solid speckled panels (9 Dec)."""
    from pyffi.formats.nif import NifFormat
    test, blend, ref, src, dst, decal = am
    ap = NifFormat.NiAlphaProperty()
    ap.flags = (src << 1) | (dst << 5) | (4 << 10) | (0x200 if test else 0) | (1 if blend else 0)
    ap.threshold = int(ref)
    for p in shape.get_properties():
        if isinstance(p, NifFormat.BSShaderPPLightingProperty):
            p.shader_flags.sf_alpha_texture = 1
            if decal:
                p.shader_flags.sf_decal_single_pass = 1
                p.shader_flags.sf_dynamic_decal_single_pass = 1
    shape.add_property(ap)
    return ap.flags


def cutout_mips(rgba, ref):
    """The mip chain (HxWx4 uint8 arrays, largest first) of an alpha-tested colour map, made so a cutout reads the same
    from far away as from near:
    - thin parts (opaque texels whose surroundings are all thinner than W/256 texels from an edge: wire, stalks, twigs)
      shrink by the 2x2 mean, but a block the mean would drop keeps its brightest texel when few neighbours pass, so a
      wire stays a continuous line at least one texel wide at every level, without the 2x2 maximum's growth of every
      edge (which made thin grass a solid clump a few levels down);
    - everything else (leaves, holes in boards) shrinks by the 2x2 mean, its alpha scaled so the share of its texels
      above the threshold stays the top level's (alpha-to-coverage mips, Castano 2010);
    - colours are averaged by alpha, and see-through texels first take their nearest opaque neighbour's colour, so no
      stray colour of the cut-away parts bleeds in at the edges or on smaller levels.
    10 Dec: with one coverage scale for the whole map, the deer fence's wire (10 texels in a 2048 atlas whose other
    parts are solid) dropped under the threshold a few levels down and only the wire's knots stayed, as dots."""
    from scipy import ndimage
    a = rgba[:, :, 3].astype(float)
    m = a > ref
    rgb = rgba[:, :, :3].astype(float)
    if m.any() and not m.all():
        iy, ix = ndimage.distance_transform_edt(~m, return_distances=False, return_indices=True)
        rgb = rgb[iy, ix]
    H, W = m.shape
    lim = max(2.0, W / 256)
    edt = ndimage.distance_transform_edt(m)
    win = int(4 * lim) | 1
    thin = m & (ndimage.maximum_filter(edt, size=win) <= lim)
    line = ndimage.maximum_filter(thin, size=win)  # the wire with the see-through texels around it
    want = float(m[~line].mean()) if (~line).any() else 0.0
    levels = [np.dstack([rgb, a]).round().clip(0, 255).astype(np.uint8)]
    while a.shape[0] > 1 or a.shape[1] > 1:
        h, w = a.shape
        ph, pw = h % 2 if h > 1 else 0, w % 2 if w > 1 else 0
        if ph or pw:
            a = np.pad(a, ((0, ph), (0, pw)), mode="edge")
            rgb = np.pad(rgb, ((0, ph), (0, pw), (0, 0)), mode="edge")
            line = np.pad(line, ((0, ph), (0, pw)), mode="edge")
        fy, fx = (2 if a.shape[0] > 1 else 1), (2 if a.shape[1] > 1 else 1)
        nh, nw = a.shape[0] // fy, a.shape[1] // fx
        a4 = a.reshape(nh, fy, nw, fx)
        wt = a4 + 1.0
        rgb = (rgb.reshape(nh, fy, nw, fx, 3) * wt[..., None]).sum((1, 3)) / wt.sum((1, 3))[..., None]
        amean, amax = a4.mean((1, 3)), a4.max((1, 3))
        line = line.reshape(nh, fy, nw, fx).any((1, 3))
        blob = ~line
        if blob.any() and 0 < want < 1:
            # the level's own cut t (its blob texels above t: the top level's share), moved onto ref by a monotonic
            # remap that keeps 0 and 255 (a plain scale could pull solid texels down to the threshold itself)
            t = float(np.clip(np.quantile(amean[blob], 1 - want), 1, 254))
            amean = np.where(amean > t, ref + 1 + (amean - t) * (254 - ref) / max(255 - t, 1e-6),
                             amean * ref / t).clip(0, 255)
        # a thin part survives where the mean would drop it: a block keeps its brightest texel's alpha when it holds
        # some of the part (max above ref), its mean is under ref and at most 2 of its 8 neighbours pass. A line stays
        # continuous, also where it meets a knot (1 or 2 passing neighbours along it); a straight edge of a thick part
        # has 3 passing neighbours on its inside, so it does not grow a texel at every level.
        keep = amean > ref
        near = ndimage.convolve(keep.astype(np.uint8), np.ones((3, 3), np.uint8), mode="constant")
        a = np.where(line & ~keep & (near <= 2) & (amax > ref), amax, amean)
        levels.append(np.dstack([rgb, a]).round().clip(0, 255).astype(np.uint8))
    return levels


def save_cutout(rgba, path, ref):
    """DXT5 with cutout_mips' chain under one header (dds.save's layout)."""
    import io
    from PIL import Image
    levels = []
    for lv in cutout_mips(rgba, ref):
        b = io.BytesIO()
        Image.fromarray(np.ascontiguousarray(lv), "RGBA").save(b, "DDS", pixel_format="DXT5")
        levels.append(b.getvalue())
    head = bytearray(levels[0][:128])
    struct.pack_into("<I", head, 8, struct.unpack_from("<I", head, 8)[0] | 0x20000)  # DDSD_MIPMAPCOUNT
    struct.pack_into("<I", head, 28, len(levels))
    struct.pack_into("<I", head, 108, struct.unpack_from("<I", head, 108)[0] | 0x400008)  # COMPLEX | MIPMAP
    with open(path, "wb") as f:
        f.write(bytes(head))
        for lv in levels:
            f.write(lv[128:])


def textures(f4, shape, cache, plan, swaps=None):
    """(texture paths, alpha mode or None, two-sided); None for a shape with nothing to draw. swaps: the piece's
    material swaps (f4_swaps): the swapped material's textures are used, and its colour remap index picks the
    palette row of a greyscale-to-palette material. Nothing is written here: plan gets the row write_textures makes
    them from ([base name, colour map, normal map, palette, remap, the alpha test its mips keep])."""
    sw = (swaps or {}).get(_mat_key(shape.material))
    mat, two, am = material(f4, shape, sw[0] if sw else None)
    t = mat["textures"] if mat else {}

    def tex(key, i):
        p = t.get(key) or (shape.textures[i] if len(shape.textures) > i else "")
        if not p:
            return None
        p = p.replace("/", "\\")
        return p if p.lower().startswith("textures\\") else "Textures\\" + p

    d_path, n_path = tex("diffuse", 0), tex("normal", 1)
    if not d_path:
        return None
    if Path(d_path.replace("\\", "/")).stem.lower().endswith("_n"):
        # a normal map in the colour slot, no material: a refraction (heat haze, water) effect shape, e.g. the water
        # pump's cRefr and the cooking fire's m_Refraction; drawn as a lit surface it is an opaque blue-grey blob
        return None
    pal = tex("palette", 3) if mat and mat.get("greyscale_to_palette") else None
    remap = sw[1] if sw and pal and sw[1] is not None else None
    base = Path(d_path.replace("\\", "/")).stem.lower().removesuffix("_d")
    if pal:
        base += "_p" + Path(pal.replace("\\", "/")).stem.lower()[-6:]
    if remap is not None:
        base += "_r%03d" % round(remap * 1000)
    if d_path not in cache:
        cache[d_path] = bool((dds.load(f4.read(d_path))[:, :, 3] < 250).any())
    alpha = cache[d_path]
    n_path = n_path if n_path and f4.has(n_path) else None
    plan.append([base, d_path, n_path, pal, remap, am[2] if alpha and am and am[0] else None])
    paths = ["textures\\nvws\\%s_%s.dds" % (base, k) for k in ("d", "n") if k == "d" or n_path]
    # an alpha mode only where F4 tests or blends and the colour map has alpha to do it with (a few materials test
    # an opaque texture: nothing to cut)
    use = am if am and (am[0] or am[1]) and alpha else None
    return paths, use, two


def write_texture(job):
    """one map of textures.json into textures\\nvws"""
    out, row, kind = job
    base, d_path, n_path, pal, remap, cut = row
    f4, target = _TEX
    if kind == "n":
        dds.save(dds.fnv_normal(dds.load(f4.read(n_path))), out, "DXT5")
        return
    diffuse = dds.load(f4.read(d_path))
    if pal:
        pimg = dds.load(f4.read(pal))
        # F4 reads the palette at v = the colour remap index when a material swap sets one, else its first row
        diffuse = dds.bake_palette(diffuse, pimg, int(round(remap * (pimg.shape[0] - 1))) if remap is not None else 0)  # keeps the diffuse's alpha
    graded = dds.grade(diffuse, target, strength=GRADE_STRENGTH)  # colour only: alpha passes through
    if cut is not None:
        save_cutout(graded, out, cut)
    else:
        dds.save(graded, out, "DXT5" if (diffuse[:, :, 3] < 250).any() else "DXT1")


_TEX = None


def _init_texture(f4, target):
    global _TEX
    _TEX = nv_own.F4Data(f4), target


def write_textures(data, work, finish, jobs):
    """The converted textures the meshes name, from textures.json, after New Vegas's own went on (nv_retex): their colour maps,
    which nv_repaint.py takes the paint from. finish, once no mesh changes its textures any more: the ones still named get their
    normal maps, the others go (a repainted piece's; 24 Dec: 488 MB nothing named were left in a build)."""
    plan = json.loads((work / "textures.json").read_text())
    folder = data / "textures" / "nvws"
    folder.mkdir(parents=True, exist_ok=True)
    named = set()
    for p in (data / "meshes" / "nvws").rglob("*.nif"):
        named |= {m.decode("latin1").lower() for m in re.findall(rb"(?i)textures\\nvws\\([^\\\0]+?)\.dds", p.read_bytes())}
    jobs_ = [(folder / ("%s_%s.dds" % (b, k)), r, k) for b, r in sorted(plan.items()) for k in ("d", "n")
             if "%s_%s" % (b, k) in named and (k == "d") != finish]
    unknown = sorted(n for n in named if n[-2:] not in ("_d", "_n") or n[:-2] not in plan)
    if unknown:
        sys.exit("meshes name textures nothing makes: %s" % ", ".join(unknown[:10]))
    gone = [p for p in folder.glob("*.dds") if p.stem not in named]
    for p in gone:
        p.unlink()
    f4 = os.environ.get("F4DATA", str(Path.home() / "f4pa" / "game" / "Data"))
    with crew.pool(jobs, _init_texture, (f4, NV_TARGET)) as pool:
        for _ in pool.imap_unordered(write_texture, jobs_, 1):
            pass
    print("textures: %d %s maps written, %d files no mesh names taken out" % (len(jobs_), "normal" if finish else "colour", len(gone)))


def surface_points(V, T, spacing):
    """Points on every triangle, no two further apart than about `spacing`."""
    pts = [V]
    A, B, C = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]
    L = np.maximum(np.linalg.norm(B - A, axis=1), np.linalg.norm(C - A, axis=1))
    for n in np.unique(np.clip(np.ceil(L / spacing).astype(int), 1, 64)):
        m = np.ceil(L / spacing).clip(1, 64).astype(int) == n
        if n == 1:
            pts.append((A[m] + B[m] + C[m]) / 3)
            continue
        u, v = np.meshgrid(np.arange(n + 1), np.arange(n + 1))
        k = (u + v) <= n
        u, v = (u[k] / n)[None, :, None], (v[k] / n)[None, :, None]
        P = A[m][:, None] + u * (B[m] - A[m])[:, None] + v * (C[m] - A[m])[:, None]
        pts.append(P.reshape(-1, 3))
    return np.vstack(pts)


def _greedy(G, order):
    """Greedy box merge over a boolean grid, growing along the axes in `order` (largest extent first)."""
    used = np.zeros_like(G)
    boxes = []
    for p in zip(*np.nonzero(G)):
        if used[p]:
            continue
        lo, hi = list(p), list(p)
        for ax in order:
            while hi[ax] + 1 < G.shape[ax]:
                sl = [slice(lo[i], hi[i] + 1) for i in range(3)]
                sl[ax] = slice(hi[ax] + 1, hi[ax] + 2)
                sl = tuple(sl)
                if G[sl].all() and not used[sl].any():
                    hi[ax] += 1
                else:
                    break
        used[tuple(slice(lo[i], hi[i] + 1) for i in range(3))] = True
        boxes.append((lo, hi))
    return boxes


def voxel_boxes(V, T, voxel):
    """Surface voxels, gaps of one voxel closed, merged greedily into boxes, each shrunk to the surface points inside it.
    A thin piece (a panel under 24 units thick) is done in 2D: its outline on its two long axes, full thickness."""
    return point_boxes(surface_points(V, T, voxel / 2), voxel)


def point_boxes(P, voxel, flat_ok=True):
    """voxel_boxes on surface points P (spaced at most voxel / 2). flat_ok False: never the 2D outline."""
    from scipy import ndimage
    lo = P.min(0) - 1e-3
    ext = P.max(0) - lo
    thin = int(np.argmin(ext))
    flat = flat_ok and ext[thin] <= 24
    vs = np.full(3, float(voxel))
    if flat:
        vs[thin] = ext[thin] + 1e-2  # one cell through the thickness
    idx = np.floor((P - lo) / vs).astype(int)
    dims = idx.max(0) + 1
    if np.prod(dims) > 20_000_000:
        return None
    G = np.zeros(dims, bool)
    G[idx[:, 0], idx[:, 1], idx[:, 2]] = True
    pad = np.pad(G, 1)
    G = ndimage.binary_closing(pad, structure=np.ones((3, 3, 3), bool))[1:-1, 1:-1, 1:-1] | G
    order = [int(a) for a in np.argsort(-ext)]
    out = []
    for b0, b1 in _greedy(G, order):
        a = lo + np.array(b0) * vs
        b = lo + (np.array(b1) + 1) * vs
        m = ((P >= a - 1e-3) & (P <= b + 1e-3)).all(1)
        if not m.any():
            q0, q1 = a, b  # a closed gap: the cell itself
        else:
            q0, q1 = np.maximum(P[m].min(0), a), np.minimum(P[m].max(0), b)
            # keep the closed cells' reach: the box spans its cells along the axes the points don't fill
            q0 = np.where(q1 - q0 < vs * 0.5, a, q0)
            q1 = np.where(q1 - q0 < vs * 0.5, b, q1)
        q1 = np.maximum(q1, q0 + 1.0)
        out.append(tuple(q0) + tuple(q1))
    return out


CONVEX_RADIUS = 0.7  # the template's convex radius (0.1 Havok units): every box's surface stands this far out


UNEVEN = 4.0  # a floor's own unevenness (sagging boards) left under its box top; anything higher gets its own box
FLOOR_MIN = 32.0  # a box narrower than this either way holds no floor a player stands on
RESIDUAL_VOXEL = (16, 32)  # what stands on a floor is boxed at half the piece's voxel, within these


_SURF = {}


def _surface(V, T, spacing):
    """surface_points, kept for the piece being converted (floor_snap and blocked_share ask for the same ones)"""
    key = (id(V), len(V), len(T), spacing)
    if key not in _SURF:
        _SURF.clear() if len(_SURF) > 8 else None
        _SURF[key] = surface_points(V, T, spacing)
    return _SURF[key]


def residual_voxel(voxel):
    return int(min(max(voxel // 2, RESIDUAL_VOXEL[0]), RESIDUAL_VOXEL[1]))


def floor_snap(boxes, V, T, voxel, depth=0, F=None):
    """Each box's top down onto the floor it holds (11 Dec, playtest: the player stood 39 units above Shack Corner -
    Large's floor). A voxel box is as tall as its voxel layer, shrunk to the surface points inside it: a floor box whose
    layer also holds the bottoms of the walls standing on the floor reaches up to the top of that layer (34 units over
    the corner's floor), and the player stands on that. Here a box holding a floor (level surfaces a player can stand
        on, float_scan.floor_samples, under at least 30% of a footprint FLOOR_MIN or more each way) ends at the floor's
    height (the level holding the most of it, less the convex radius: sagging boards a few units higher stay just
    under the top), and the surface points more than UNEVEN over the floor inside it (the wall bottoms, a trim strip,
    a second storey) get boxes of their own (3D, residual_voxel), snapped the same way, so nothing loses its collision.
    Boxes with no floor in them are kept. Returns (boxes, the number of boxes lowered)."""
    from float_scan import floor_samples, STEP as FLOOR_STEP
    F = floor_samples(V, T) if F is None else F
    if not len(F):
        return boxes, 0
    P = _surface(V, T, voxel / 2)
    out, lowered = [], 0
    for bx in boxes:
        x0, y0, z0, x1, y1, z1 = bx
        if min(x1 - x0, y1 - y0) < FLOOR_MIN:  # a rail's top board, a post: nothing to stand on
            out.append(bx)
            continue
        m = (F[:, 0] >= x0) & (F[:, 0] <= x1) & (F[:, 1] >= y0) & (F[:, 1] <= y1) & (F[:, 2] >= z0 - 1) & (F[:, 2] <= z1 + 1)
        if not m.any():
            out.append(bx)
            continue
        # the floor's height: the level with the most floor within 2 units of it (the median of that band), so beams
        # or a lower floor in the same tall box don't pull it down; it must cover 30% of the box's footprint by itself
        # (a sloped roof spread over many levels, or a ledge, is not a floor)
        zs = np.sort(F[m, 2])
        cnt = np.searchsorted(zs, zs + 2.0, side="right") - np.searchsorted(zs, zs - 2.0, side="left")
        zm = zs[int(np.argmax(cnt))]
        band = m & (np.abs(F[:, 2] - zm) <= 2.0)
        cells = len(np.unique(np.floor(F[band, :2] / FLOOR_STEP), axis=0))  # the samples' own spacing
        if cells * FLOOR_STEP ** 2 < 0.3 * max((x1 - x0) * (y1 - y0), 1.0):
            out.append(bx)
            continue
        zf = float(np.median(F[band, 2]))
        if z1 <= zf + 1.0:
            out.append(bx)
            continue
        top = zf - CONVEX_RADIUS
        out.append((x0, y0, min(z0, top - 1.0), x1, y1, top))
        lowered += 1
        r = P[(P[:, 0] >= x0 - 1e-3) & (P[:, 0] <= x1 + 1e-3) & (P[:, 1] >= y0 - 1e-3) & (P[:, 1] <= y1 + 1e-3)
              & (P[:, 2] > zf + UNEVEN) & (P[:, 2] <= z1 + 1e-3)]
        if len(r) >= 3:
            # in 3D at a finer voxel: a 2D outline of what stands on the floor (a thin slab of wall bottoms and
            # raised boards) spread a lid over the whole floor (ShackPrefabCompleteLg01's upper floor, 57 up)
            rb = point_boxes(r, residual_voxel(voxel), flat_ok=False)
            if rb and depth < 2:  # a floor higher up in this box (a second storey) gets the same treatment
                rb, k = floor_snap(rb, V, T, residual_voxel(voxel), depth + 1, F)
                lowered += k
            if rb:
                out += rb
    return out, lowered


TREAD_DEPTH = 40.0  # a tread is at most this deep along the run
TREAD_WIDTH = 24.0  # and at least this wide across it
BESIDE_MIN = 48.0 * 48.0  # less floor than this beside the stair: the stair is the whole piece (stair_hulls as before)
STAIR_MARGIN = 8.0  # the stair's stringers and the treads' ends past the floor samples: out of the box pass with it


def _patches(F):
    """Level patches of floor samples F: each z band (samples within 2 units of the next) split into 8-connected
    pieces on a STEP grid. Returns [(z, mins (x, y), maxs (x, y), cells)]."""
    from scipy import ndimage
    from float_scan import STEP as FS
    if not len(F):
        return []
    order = np.argsort(F[:, 2])
    z = F[order, 2]
    cut = np.flatnonzero(np.diff(z) > 2.0) + 1
    out = []
    for idx in np.split(order, cut):
        Q = F[idx]
        g = np.floor(Q[:, :2] / FS).astype(int)
        g0 = g.min(0)
        grid = np.zeros(tuple(g.max(0) - g0 + 1), bool)
        grid[tuple((g - g0).T)] = True
        lab, n = ndimage.label(grid, structure=np.ones((3, 3), int))
        pl = lab[tuple((g - g0).T)]
        for k in range(1, n + 1):
            R = Q[pl == k]
            out.append((float(np.median(R[:, 2])), R[:, :2].min(0), R[:, :2].max(0), int((lab == k).sum())))
    return out


def stair_layout(V, T):
    """Where a stair piece's stair is, from its treads (12 Dec, playtest: Shack Stairwell Floor's ramp filled the whole
    256-unit room beside and under its 100-unit stairs, "like there was an invisible wall"; Shack Steps 01's ramp ran
    along its longest axis, across the steps). Treads: level patches at most TREAD_DEPTH deep along one axis and at least
    TREAD_WIDTH wide across it, rising 4-30 units from one to the next 6-48 units apart; the axis with the longest such
    run of treads is the stair's. Returns dict(ax, sign (+1: the stair rises towards +ax), w0, w1 (its width across),
    front (the top tread's edge facing down the stair), foot (the bottom tread's outer edge), z_top, z_bot (the floor
    the stair starts from), n (treads)), or None."""
    from float_scan import floor_samples
    F = floor_samples(V, T)
    lo = V.min(0)
    P = _patches(F)
    best = None
    for ax in (0, 1):
        o = 1 - ax
        c = [p for p in P if p[2][ax] - p[1][ax] <= TREAD_DEPTH and p[2][o] - p[1][o] >= TREAD_WIDTH and p[0] > lo[2] + 4]
        c.sort(key=lambda p: (p[1][ax] + p[2][ax]) / 2)
        pos = [(p[1][ax] + p[2][ax]) / 2 for p in c]
        for sign in (1, -1):
            # the longest chain of treads rising (sign +1: towards +ax) by 4-30 units every 6-48 units
            L, prev = [1] * len(c), [-1] * len(c)
            for j in range(len(c)):
                for i in range(j):
                    da, dz = pos[j] - pos[i], (c[j][0] - c[i][0]) * sign
                    if 6 <= da <= 48 and 4 <= dz <= 30 and L[i] + 1 > L[j]:
                        L[j], prev[j] = L[i] + 1, i
            if not c:
                continue
            j = int(np.argmax(L))
            chain = []
            while j >= 0:
                chain.append(c[j])
                j = prev[j]
            if best is None or len(chain) > best[0]:
                best = (len(chain), ax, sign, chain)
    if best is None or best[0] < 2:
        return None
    n, ax, sign, chain = best
    o = 1 - ax
    top = max(chain, key=lambda p: p[0])
    bot = min(chain, key=lambda p: p[0])
    w0, w1 = min(p[1][o] for p in chain), max(p[2][o] for p in chain)
    front = top[1][ax] if sign > 0 else top[2][ax]  # rising towards +ax: the top tread's low edge faces down the stair
    foot = bot[1][ax] if sign > 0 else bot[2][ax]
    # the floor at the foot: the highest level patch (4 cells or more: not a nail head) under the bottom tread, across
    # the stair, within 40 of its edge; else the piece's bottom
    under = [p[0] for p in P if p[0] < bot[0] - 3 and p[3] >= 4 and p[2][o] >= w0 and p[1][o] <= w1
             and p[1][ax] - 40 <= foot <= p[2][ax] + 40]
    z_bot = float(max(under)) if under else float(lo[2])
    # floor beside the stair, at its foot's level, along its run: the piece is more than the stair (a stairwell)
    run0, run1 = sorted((front, foot))
    side = ((F[:, o] < w0 - 16) | (F[:, o] > w1 + 16)) & (F[:, ax] >= run0) & (F[:, ax] <= run1) & \
        (np.abs(F[:, 2] - z_bot) <= 4)
    beside = len(np.unique(np.floor(F[side, :2] / 8.0), axis=0)) * 64.0 if side.any() else 0.0
    return dict(ax=ax, sign=sign, w0=float(w0), w1=float(w1), front=float(front), foot=float(foot),
                z_top=float(top[0]), z_bot=z_bot, n=n, beside=beside)


def stair_collision(V, T, from_treads=False):
    """A stair piece's collision: a convex ramp of 45 degrees at most over the stair's own footprint (stair_layout),
    and for everything else in the piece (a floor round a stairwell, the floor above it, rails) the ordinary voxel boxes
    with floor_snap. A stair as wide as the piece keeps stair_hulls (its landing as slices), along the treads' axis.
    Returns (kind, convex point lists)."""
    st = stair_layout(V, T)
    if st is None:
        raise ValueError("no treads found")
    lo, hi = V.min(0), V.max(0)
    ax, o, sign = st["ax"], 1 - st["ax"], st["sign"]
    if st["beside"] < BESIDE_MIN and not from_treads:
        try:
            return "stair", s2.stair_hulls(V, ax=ax)
        except ValueError as x:  # no rising run in its slices: the ramp from the treads, as for a stairwell
            print("  stair_hulls: %s; the ramp from the treads" % x)
    w0, w1, front, z_top, z_bot = st["w0"], st["w1"], st["front"], st["z_top"], st["z_bot"]
    # r: distance down the stair from the top tread's front edge
    r_foot = (front - st["foot"]) * sign
    extra = max(0.0, (z_top - z_bot) - r_foot)  # the base reaches out until the ramp is 45 degrees at most
    r_bot = r_foot + extra
    a_bot = front - sign * r_bot
    ramp = []
    for w in (w0, w1):
        for a, z in ((a_bot, z_bot), (front, z_bot), (front, z_top)):
            p = [0.0, 0.0, 0.0]
            p[ax], p[o], p[2] = a, w, z
            ramp.append(p)
    # the stair's own triangles (treads, risers, stringers under the ramp) leave the box pass; the top tread, the floor
    # under the stair and anything standing over the ramp stay
    tv = V[T]  # (n, 3, 3)
    r = (front - tv[:, :, ax]) * sign
    zr = z_top - np.clip(r, 0, None)
    inside = ((r >= -1) & (r <= r_bot + 1) & (tv[:, :, o] >= w0 - STAIR_MARGIN) & (tv[:, :, o] <= w1 + STAIR_MARGIN)
              & (tv[:, :, 2] > z_bot + 1) & (tv[:, :, 2] <= zr + 12)).all(1)
    # headroom over the stair: points 20 and 36 over the ramp, along the stair and across it (16 in from its ends),
    # must stay out of the boxes (a coarse box over Shack Stairwell Floor's upper floor spanned its stairwell, 176 up)
    probes = []
    for rr in np.arange(0.0, r_foot + 0.1, 8.0):
        for w in np.arange(w0 + 16, w1 - 15.9, 8.0):
            for h in (20.0, 36.0):
                p = [0.0, 0.0, 0.0]
                p[ax], p[o], p[2] = front - sign * rr, w, z_top - rr + h
                probes.append(p)
    tag, boxes = box_collision(V, T[~inside], np.array(probes))
    if from_treads:
        boxes, nclip = under_ramp(boxes, ax, sign, front, r_bot, w0, w1, z_top)
        if nclip:
            print("  stair from its treads: %d boxes cut to under the ramp" % nclip)
    hulls = [np.array(ramp)]
    for b in boxes:
        b0, b1 = np.array(b[:3], float), np.maximum(np.array(b[3:], float), np.array(b[:3], float) + 1.0)
        hulls.append(np.array([(x, y, z) for x in (b0[0], b1[0]) for y in (b0[1], b1[1]) for z in (b0[2], b1[2])]))
    print("  stair from its treads: ramp %s %.0f..%.0f (45 deg), across %.0f..%.0f, z %.0f..%.0f, %d treads; "
          "the rest %s x%d (%d stair triangles out)" % ("xy"[ax], a_bot, front, w0, w1, z_bot, z_top, st["n"], tag,
                                                       len(boxes), int(inside.sum())))
    return "stairpart" + tag[len("boxes"):] if tag.startswith("boxes") else "stairpart", hulls


def under_ramp(boxes, ax, sign, front, r_bot, w0, w1, z_top):
    """Boxes cut so none sticks up through a ramp (13 Dec, stair_test on the Guard Tower: the beams under its deck and
    the stringer under its treads came out as 12-unit voxel boxes 7 to 15 over the ramp, at y 37..52, and the player
    stopped there, 35 under the deck). The part of a box over the ramp's run (r 0..r_bot, across w0..w1) keeps only what
    lies under the ramp's lowest point over it; a box standing well over the ramp (its top 24 over the ramp's highest
    point there: a post or rail) stays whole; the part off the run stays as it was."""
    o = 1 - ax
    out, nclip = [], 0
    for b in boxes:
        b = list(b)
        if b[3 + o] <= w0 or b[o] >= w1:
            out.append(tuple(b))
            continue
        # the box's ends along the run, as distances r down from the top tread's front
        ra, rb = sorted(((front - b[ax]) * sign, (front - b[3 + ax]) * sign))
        lo_r, hi_r = max(ra, 0.0), min(rb, r_bot)
        if hi_r <= lo_r:
            out.append(tuple(b))
            continue
        z_low, z_high = z_top - hi_r, z_top - lo_r
        if b[2] >= z_high or b[5] <= z_low or b[5] > z_high + 24:
            out.append(tuple(b))
            continue
        nclip += 1
        # the pieces off the run (before r 0, after r_bot) as they were
        for r0, r1 in ((ra, min(rb, 0.0)), (max(ra, r_bot), rb)):
            if r1 - r0 > 1:
                p = list(b)
                a0, a1 = sorted((front - sign * r0, front - sign * r1))
                p[ax], p[3 + ax] = a0, a1
                out.append(tuple(p))
        if b[2] < z_low - 1:
            p = list(b)
            a0, a1 = sorted((front - sign * lo_r, front - sign * hi_r))
            p[ax], p[3 + ax], p[5] = a0, a1, z_low - 1
            out.append(tuple(p))
    return out, nclip


NAV_CELL = 8.0      # nav_groups' voxel
NAV_RADIUS = 16.0   # an actor's room to the side (a space at least this far from every box in it, across)
NAV_HEIGHT = 104.0  # and its room upwards: under a table (80) is no way through, a doorway (146) is
NAV_FLOOR = 40.0    # from the ground: room that starts higher (the sky over a wall's top) is nobody's way
NAV_KEEP = 144.0    # how high over its floor the room is kept clear: the cutter takes navmesh up to 128 under a box
                    # (NavMeshOverlap 0x006987d0), so a group joined over a doorway stays above that, with 16 to spare


def nav_space(boxes):
    """Where an actor fits round and inside a piece: voxels of the piece's bounds (NAV_CELL) no box fills, at least
    NAV_RADIUS from every box across (the bounds' sides are open), in a column of such voxels NAV_HEIGHT tall or open to
    the top (nothing over it), starting within NAV_FLOOR of the piece's bottom. (lo, mask): under a table (80) is no room, a doorway (146) and the sky over a wall are."""
    from scipy import ndimage
    B = np.array(boxes, float)
    lo, hi = B[:, :3].min(0), B[:, 3:].max(0)
    n = np.maximum(1, np.ceil((hi - lo) / NAV_CELL).astype(int))
    full = np.zeros(n, bool)
    for b in B:
        i0 = np.floor((b[:3] - lo) / NAV_CELL + 1e-6).astype(int)
        i1 = np.maximum(i0 + 1, np.ceil((b[3:] - lo) / NAV_CELL - 1e-6).astype(int))
        full[i0[0]:i1[0], i0[1]:i1[1], i0[2]:i1[2]] = True
    room = np.zeros(n, bool)
    for k in range(n[2]):
        free = np.pad(~full[:, :, k], 1, constant_values=True)
        room[:, :, k] = ndimage.distance_transform_edt(free)[1:-1, 1:-1] * NAV_CELL >= NAV_RADIUS
    need = int(np.ceil(NAV_HEIGHT / NAV_CELL))
    keep = int(np.ceil(NAV_KEEP / NAV_CELL))
    space = np.zeros(n, bool)
    for x in range(n[0]):
        for y in range(n[1]):
            col = room[x, y]
            k = 0
            while k < n[2]:
                if not col[k]:
                    k += 1
                    continue
                e = k
                while e < n[2] and col[e]:
                    e += 1
                if (e - k >= need or e == n[2]) and k * NAV_CELL <= NAV_FLOOR:
                    space[x, y, k:min(e, k + keep)] = True  # what's higher may join
                k = e
    return lo, space


def nav_void(box, lo, space):
    """does box (x0, y0, z0, x1, y1, z1) take in any of nav_space's room?"""
    b = np.array(box, float)
    i0 = np.clip(np.floor((b[:3] - lo) / NAV_CELL + 1e-6).astype(int), 0, space.shape)
    i1 = np.clip(np.ceil((b[3:] - lo) / NAV_CELL - 1e-6).astype(int), 0, space.shape)
    return bool(space[i0[0]:i1[0], i0[1]:i1[1], i0[2]:i1[2]].any())


def nav_groups(boxes, limit=64):
    """The boxes in groups, each its own collision object (13 Dec, settler_door_test: a settler went round a wall line
    instead of through its doorway). New Vegas makes one navmesh obstacle per collision object of a ref
    (RegisterCollisionObstacles 0x006c2210, layers 2/4/10/20/28) and cuts its whole bounding box (UpdateObstacleBounds
    0x006c2650, GetAabb) out of every navmesh triangle less than 128 under it (NavMeshOverlap 0x006987d0); one object
    for the whole piece filled every doorway, arch and gap. Boxes join while their joint bounding box keeps no room for
    an actor (nav_space, nav_void), the pair that grows least first. A piece with no opening stays one group, as before."""
    if len(boxes) < 2 or len(boxes) > limit:
        return [list(boxes)]
    B = np.array(boxes, float)
    if B[:, 5].max() - B[:, 2].min() < 48.0:  # an obstacle under 48 tall cuts nothing (0x006c3440): no need
        return [list(boxes)]
    groups = [[tuple(b)] for b in boxes]
    lo, space = nav_space(boxes)

    def bb(g):
        B = np.array(g, float)
        return np.concatenate([B[:, :3].min(0), B[:, 3:].max(0)])

    def vol(b):
        return float(np.prod(np.maximum(b[3:] - b[:3], 1.0)))

    bad = set()
    while True:
        best = None
        for i in range(len(groups)):
            bi = bb(groups[i])
            for j in range(i + 1, len(groups)):
                key = (tuple(groups[i]), tuple(groups[j]))
                if key in bad:
                    continue
                bj = bb(groups[j])
                m = np.concatenate([np.minimum(bi[:3], bj[:3]), np.maximum(bi[3:], bj[3:])])
                grow = vol(m) - vol(bi) - vol(bj)
                if best is None or grow < best[0]:
                    best = (grow, i, j, key)
        if best is None:
            return groups
        _g, i, j, key = best
        B = np.array(groups[i] + groups[j], float)
        if nav_void(np.concatenate([B[:, :3].min(0), B[:, 3:].max(0)]), lo, space):
            bad.add(key)
            continue
        groups[i] = groups[i] + groups[j]
        del groups[j]


def nav_parts(tpl, tpl_path, groups):
    """groups[1:] as collision objects of their own, each on a child NiNode of the root (model space, unmoved), from a
    fresh copy of the piece's template: its fixed body, layer and material, its shape the group's boxes"""
    from pyffi.formats.nif import NifFormat
    root = tpl.roots[0]
    for k, g in enumerate(groups[1:], 1):
        d = fnvnif.load(str(tpl_path))
        fnvnif.boxes_collision(d, g)
        co = next(b for b in d.roots[0].tree() if isinstance(b, NifFormat.bhkCollisionObject))
        node = NifFormat.NiNode()
        node.name = ("NavPart%d" % k).encode()
        node.flags = 14
        node.rotation.set_identity()
        node.scale = 1.0
        co.target = node
        node.collision_object = co
        root.add_child(node)


TREADS_MIN = 4  # a stair found by its treads alone (no stair word in the name): at least this many


F4_COLLISION = "Fallout 4's"  # pieces.tsv: one box over the piece until f4_collision.py puts Fallout 4's shapes there, or stops the build


def f4_solid(model, cache):
    """has the piece solid collision in Fallout 4? (a third of the conversion's time went into boxes f4_collision.py then replaced)"""
    import f4_collision
    import f4_piece
    return any(s["layer"] in f4_collision.SOLID and len(s.get("T", s.get("V")))
               for s in f4_collision.f4_havok.piece_collision(f4_piece.cached(model, cache)))


def collision(V, T, edid):
    if any(w in edid.lower() for w in STAIR_WORDS):
        try:
            return stair_collision(V, T)
        except Exception as x:
            print("  stair ramp failed (%s), boxes instead" % x)
    elif V[:, 2].max() - V[:, 2].min() > 48:
        # a stair inside a piece not named one (13 Dec, playtest: the Guard Tower's stair, "I couldn't really walk up
        # the stairs efficiently, or I had to hop around": 6 treads of 22 units as 16-unit voxel boxes, steps the
        # player can't take). Found by its treads (stair_layout), at least TREADS_MIN of them; the ramp over the
        # treads only, the rest boxes (never stair_hulls, which ramps the piece's whole width). Of the 58 walkable
        # pieces only the Guard Tower has one (6 treads); the prefabs and railings show 2 or 3 level patches.
        try:
            st = stair_layout(V, T)
            if st is not None and st["n"] >= TREADS_MIN:
                print("  stair found by its treads (%d)" % st["n"])
                return stair_collision(V, T, from_treads=True)
        except Exception as x:
            print("  stair by treads failed (%s), boxes instead" % x)
    return box_collision(V, T)


def probe_share(boxes, probes):
    """the share of probe points inside any box (its convex radius included)"""
    if probes is None or not len(probes) or not boxes:
        return 0.0
    B = np.array(boxes, float)
    q = probes[:, None, :]
    inb = ((q >= B[None, :, :3] - CONVEX_RADIUS) & (q <= B[None, :, 3:] + CONVEX_RADIUS)).all(2).any(1)
    return float(inb.mean())


def box_collision(V, T, probes=None):
    """voxel boxes, floor_snap, and a finer voxel while open floor is blocked (blocked_share) or a probe point that must
    stay clear (stair_collision's headroom over its ramp) is inside a box"""
    found = {}
    pick = None
    for vox in (8, 12, 16, 24, 32, 48, 64):
        boxes = voxel_boxes(V, T, vox)
        if boxes is not None:
            found[vox] = boxes
            if len(boxes) <= 16:
                pick = vox, boxes
                break
    if pick is None:
        for vox, boxes in sorted(found.items()):
            if len(boxes) <= MAX_BOXES:
                pick = vox, boxes
                break
    if pick is None:
        lo, hi = V.min(0), V.max(0)
        return "bounds", [tuple(lo) + tuple(hi)]
    vox, boxes = pick
    import float_scan
    F = float_scan.floor_samples(V, T)
    boxes, lowered = floor_snap(boxes, V, T, vox, F=F)
    share, area = blocked_share(V, T, boxes, F)
    ps = probe_share(boxes, probes)
    if (share > BLOCKED_MAX and area >= BLOCKED_AREA) or ps > 0:
        # a coarse voxel box spans a room (Shack Corner - Large: 34 to 178 up over its back third): the coarsest finer
        # voxel that leaves the open floor clear, else the one that blocks least
        best = (share + ps, vox, boxes, lowered, share)
        for v in sorted((v for v in found if v < vox), reverse=True):
            b2, l2 = floor_snap(found[v], V, T, v, F=F)
            if len(b2) > MAX_FINE_BOXES:
                continue
            # (not "s2": that name is the spike2_convert module, and a local of it broke every stair's ramp, 11 Dec)
            sh = blocked_share(V, T, b2, F)[0]
            p2 = probe_share(b2, probes)
            if sh + p2 < best[0]:
                best = (sh + p2, v, b2, l2, sh)
            if sh <= BLOCKED_MAX and p2 == 0:
                break
        _, vox, boxes, lowered, share = best
    return "boxes%d" % vox + ("f%d" % lowered if lowered else "") + ("b%d" % round(100 * share) if share > BLOCKED_MAX
                                                                      else ""), boxes


BLOCKED_MAX = 0.05
BLOCKED_AREA = 96.0 * 96.0  # less blocked floor than this (a corner of a shelf, under a lamp) is not worth more boxes
MAX_FINE_BOXES = 256


def blocked_share(V, T, boxes, P):
    """(the share of a piece's open floor under collision in the air, float_scan.blocked; that floor's area)"""
    import float_scan
    if not len(P):
        return 0.0, 0.0
    opn, blk = float_scan.blocked(V, T, [(np.array(b[:3]), np.array(b[3:]), CONVEX_RADIUS) for b in boxes], P,
                                  _surface(V, T, 4.0))
    return float(blk.sum() / max(opn.sum(), 1)), float(blk.sum()) * float_scan.STEP ** 2


def cp_lines(fid, d):
    cps = d.get("connect_points") or []
    if isinstance(cps, str):
        import ast
        cps = ast.literal_eval(cps)
    out = []
    for c in cps:
        if c["name"] == "P-WS-Origin" or not c.get("t"):
            continue
        w, x, y, z = c["rot"]
        out.append("%X %s %.3f %.3f %.3f %.2f" % (fid, c["name"], *c["t"], np.degrees(2 * np.arctan2(z, w))))
    return out


CONNECT_HEAD = ("# connect.txt (convert_all.py): every connect point (BSConnectPoint::Parents) of each converted piece, read"
                " from its F4 nif\n# in the piece's model space (New Vegas units, the parent node's transform applied)."
                " P-WS-Snap is where F4 attaches\n# power wires. Columns: form id (hex, no mod index), point name, x y z,"
                " rotation quaternion w x y z, yaw (degrees)\n")


def connect_points(path, nodes, fid):
    """connect.txt lines for an F4 nif: each BSConnectPoint::Parents point, its translation and rotation taken through
    its parent node (f4nif.read's model-space node transforms; the default parent WorkshopConnectPoints is usually no
    node at all, so the point is in model space already)."""
    from scipy.spatial.transform import Rotation
    d = f4nif.NifFile.from_path(str(path))
    out = []
    for b in d.blocks:
        t = type(b).__name__
        if "ConnectPoint" not in t or "Parent" not in t:
            continue
        for c in b.connect_points:
            x = nodes.get(f4nif._str(c.parent).strip()) or f4nif.Xf()
            q = c.rotation
            R = x.R @ Rotation.from_quat([q.x, q.y, q.z, q.w]).as_matrix()
            P = x.apply(np.array([list(c.translation)], float))[0]
            qx, qy, qz, qw = Rotation.from_matrix(R).as_quat()
            if qw < 0 or (qw == 0 and qz < 0):  # q and -q are the same rotation: write the one with w >= 0
                qx, qy, qz, qw = -qx, -qy, -qz, -qw
            yaw = np.degrees(np.arctan2(R[1, 0], R[0, 0]))
            name = "_".join(f4nif._str(c.name).split())
            out.append("%X %s %.3f %.3f %.3f %.5f %.5f %.5f %.5f %.2f" % (fid, name, *P, qw, qx, qy, qz, yaw))
    return out


# Junk walls (11 Dec): F4 gives its 11 junk wall pieces no snap points (only P-WS-Origin and P-WS-SinkMax), so they
# were placed by hand there. The converter adds a "P-JunkWall" point at each free end of the wall's line, on the
# ground, facing outward: plain name to plain name, so any end meets any other end and the walls chain (straight
# walls, the door and gate walls, and the corner's two arm ends). The name is only theirs: nothing else snaps to it.
JUNK_PREFIX = "workshop_junkwall"
JUNK_INSET = 6.0  # units: the points sit this far in from the mesh's end, so neighbours overlap a little (rough ends)


def _mode(v, step=10.0):
    """the most common value of v, to the nearest step (the wall's line among its braces and props)"""
    b = np.round(np.asarray(v) / step)
    vals, counts = np.unique(b, return_counts=True)
    return float(vals[np.argmax(counts)] * step)


def _cp_line(fid, name, x, y, z, a_deg):
    """a connect.txt line for a point facing a_deg (counter-clockwise from +Y): a rotation about z by a_deg"""
    h = np.radians(a_deg) / 2
    return "%X %s %.3f %.3f %.3f %.5f %.5f %.5f %.5f %.2f" % (fid, name, x, y, z, np.cos(h), 0.0, 0.0, np.sin(h), a_deg)


def junk_points(edid, V, fid):
    """connect.txt lines with the P-JunkWall end points of a junk wall piece (model space, z 0 = its ground)."""
    e = edid.lower()
    if not e.startswith(JUNK_PREFIX):
        return []
    low = V[V[:, 2] < 80]
    if "corner" in e:  # an L: one arm along x (at y < 0), the other along y (at x > 0); the free ends are -x and +y
        yh = _mode(low[low[:, 1] < 0][:, 1])
        xv = _mode(low[low[:, 0] > 0][:, 0])
        arm_x = low[np.abs(low[:, 1] - yh) < 30]
        arm_y = low[np.abs(low[:, 0] - xv) < 30]
        return [_cp_line(fid, "P-JunkWall", arm_x[:, 0].min() + JUNK_INSET, yh, 0.0, 90.0),
                _cp_line(fid, "P-JunkWall", xv, arm_y[:, 1].max() - JUNK_INSET, 0.0, 0.0)]
    y0 = _mode(low[:, 1])
    line = low[np.abs(low[:, 1] - y0) < 30]
    return [_cp_line(fid, "P-JunkWall", line[:, 0].min() + JUNK_INSET, y0, 0.0, 90.0),
            _cp_line(fid, "P-JunkWall", line[:, 0].max() - JUNK_INSET, y0, 0.0, -90.0)]


def nv_marker(tpl, nv, sh, i):
    """A shape of an F4 marker model (the wire's spline end marker: effect shapes with no texture) as New Vegas draws
    its own markers: named EditorMarker:i, with the no-lighting shader and material of New Vegas's own furniture marker
    (meshes\\markers\\furnituremarker01.nif's EditorMarker:0, a fresh read per shape). With BSXFlags 0x20 on the root
    (set by the caller) the game leaves EditorMarker shapes out (the GECK shows them)."""
    import io
    from pyffi.formats.nif import NifFormat
    shp = fnvnif.add_part(tpl, {"name": "EditorMarker:%d" % i, "V": sh.V, "N": sh.N, "UV": sh.UV, "tris": sh.tris,
                                "weights": None, "textures": [], "alpha": False, "double_sided": False})
    src = NifFormat.Data()
    src.read(io.BytesIO(nv.read(r"meshes\markers\furnituremarker01.nif")))
    em = next(b for b in src.roots[0].tree() if isinstance(b, NifFormat.NiTriBasedGeom) and fnvnif._name(b) == "EditorMarker:0")
    shp.num_properties = 0
    shp.properties.update_size()
    for p in em.get_properties():
        shp.add_property(p)
    return shp


def marker_root(tpl):
    """The root as New Vegas's markers have it: BSXFlags 0x20 (editor marker) only, no collision."""
    from pyffi.formats.nif import NifFormat
    root = tpl.roots[0]
    for e in root.get_extra_datas():
        if isinstance(e, NifFormat.BSXFlags):
            e.integer_data = 0x20
    for b in root.tree():
        if isinstance(b, NifFormat.NiAVObject) and getattr(b, "collision_object", None) is not None:
            b.collision_object = None


# ---- Furniture (phase 2, 11 Dec): F4's seats and beds as New Vegas FURN, its crafting stations as New Vegas's own ----
#
# Fallout 4 keeps a seat in the FURN record, not the nif: SNAM, 24 bytes per seat (x y z, the seated actor's heading in
# radians, a keyword, entry flags 1 front 2 behind 4 right 8 left), in model space; z is the floor under the seat and
# the animation lifts the actor (seats ~31 units, beds ~40). New Vegas keeps the markers in the nif (BSFurnitureMarker
# "FRN": offset, heading x1000, marker type) and enables them in the FURN record (MNAM bit i = the nif's marker i;
# bit 30 sit, bit 31 sleep: TESFurniture::GetCanSitOn 0x005093f0 / GetCanSleepOn 0x00509420). A New Vegas marker is
# where the actor stands before the enter animation, facing into the furniture; the animation then carries it a fixed
# distance. The distances below are measured off New Vegas's own furniture (Chair01, Chair03, the Caesar and Papa
# thrones, BedTwin01, BedQueen01, NavalCot01, the bedrolls, DinerStool01), each pair of markers solved for the one
# seat they share:
#   11 sit from the seated actor's left, 12 from its right: 51.55 units sideways into the seat
#   14 sit from the front: 55.1 units, the actor turns round and sits
#   15 bar stool: 47.2 forward and 18.9 to the left (measured in the game, furn_test.py: New Vegas's own stool
#      read 41 and 20.5 with its centre guessed, and seated the player 6.4 off)
#   1 / 2 bed, entered from either long side: 68.65 across, then 15.26 towards the head end; 1 when the head is on the
#     entering actor's left, 2 on its right
#   3 / 4 floor bed (bedroll, mattress on the ground): 56.1 across, 1 / 2 likewise
# New Vegas's seat height above its marker (30-32) is F4's (30-33), so markers stay on the floor. Beds: New Vegas lays
# the actor ~37 above the floor, F4's beds are 38-43.
# The fGameSetting fFurnitureMarkerNNDeltaX/Y/Z are all 0 (the GECK's defaults; FalloutNV.esm sets none).
F4_MASTERS = ("Fallout4.esm",)  # never a DLC's: every piece is the base game's, and a player with the DLCs gets what one without them does
SIT_KW = {"AnimFurnChairSitAnims", "AnimFurnCouch", "AnimFurnPicnicTable", "AnimFurnBarStool"}
SIT_SIDE, SIT_FRONT = 51.55, 55.1
STOOL_FWD, STOOL_LEFT = 47.2, 18.9  # measured in the lab (the lab): DinerStool01's guess was 41, 20.5
BED_ACROSS, BED_HEAD = 68.65, 15.26
FLOOR_ACROSS, FLOOR_HEAD = 56.1, {3: -2.2, 4: 2.2}
FURN_SRC = 0x00022897   # ChairVault01L: a plain New Vegas FURN (EDID OBND FULL MODL MODT MNAM)
CRAFT_SRC = {"workbench": 0x00075005,   # WorkBench: CraftingWorkbenchRecipesScript, showrecipemenu WorkbenchRecipes
             "campfire": 0x0013E3FA}    # CampfireCrafting01: CraftingCampfireRecipesScript, CampfireRecipes
NAMES = (("sleepingbag", "Sleeping Bag"), ("groundsleep", "Mattress"), ("cot", "Cot"), ("bed", "Bed"),
         ("ottoman", "Ottoman"), ("couch", "Couch"), ("picnic", "Picnic Table"), ("bench", "Bench"),
         ("stool", "Stool"), ("chair", "Chair"))


def _all_records(b, rtype):
    """(header, data) of every rtype record in every top-level group of that type. The shared esp.records stops at the
    first group, and Fallout4.esm has two FURN groups (the second, 18 KB, holds WorkshopNpcBedGroundSleep01)."""
    import zlib
    o = 24 + struct.unpack_from("<I", b, 4)[0]
    while o < len(b):
        size = struct.unpack_from("<I", b, o + 4)[0]
        if b[o:o + 4] == b"GRUP" and b[o + 8:o + 12] == rtype.encode():
            r, end = o + 24, o + size
            while r < end:
                rs, flags = struct.unpack_from("<II", b, r + 4)
                if b[r:r + 4] == b"GRUP":
                    r += rs
                    continue
                data = b[r + 24:r + 24 + rs]
                yield b[r:r + 24], zlib.decompress(data[4:]) if flags & 0x40000 else data
                r += 24 + rs
        o += size


def f4_furniture(f4dir):
    """edid (lower case) -> F4 FURN data: seats [(x, y, z, heading, entry)], keyword names."""
    kw, furn = {}, {}
    for m in F4_MASTERS:
        p = Path(f4dir) / m
        if not p.exists():
            continue
        b = p.read_bytes()
        for h, d in _all_records(b, "KYWD"):
            kw[esp.form_id(h) & 0xFFFFFF] = dict(esp.subrecords(d)).get("EDID", b"").rstrip(b"\0").decode("latin1")
        for h, d in _all_records(b, "FURN"):
            subs = esp.subrecords(d)
            sd = dict(subs)
            e = sd.get("EDID", b"").rstrip(b"\0").decode("latin1").lower()
            kwda = sd.get("KWDA", b"")
            ids = struct.unpack("<%dI" % (len(kwda) // 4), kwda)
            seats = []
            for k, v in subs:
                if k == "SNAM":
                    for o in range(0, len(v) - 23, 24):
                        x, y, z, r, _k, ent = struct.unpack_from("<4fII", v, o)
                        seats.append((x, y, z, r, ent & 0xFF))
            furn[e] = dict(ids=ids, seats=seats or [(0.0, 0.0, 0.0, 0.0, 0xFF)])
    for f in furn.values():
        f["kw"] = {kw.get(i & 0xFFFFFF, "") for i in f.pop("ids")}
    return furn


def _mat_key(p):
    """a material path as F4 compares them: lower case, backslashes, from under Materials\\"""
    p = (p or "").replace("/", "\\").lower()
    return p.split("materials\\", 1)[-1]


def f4_swaps(f4dir, pieces):
    """edid (lower case) -> {material key: (replacement material, colour remap index or None)}: F4's material swaps
    (MSWP), named by the piece's record (MODS after its MODL). F4 builds variants this way on one shared model: the
    wall flags (BOS, Institute, Railroad, USA on FlagWallMinutemen01.nif), every framed painting (one blank canvas
    material swapped for each picture), the dirty and weathered furniture, the painted doors. The MODS form ID is
    resolved through the record's own file's master list."""
    want = {(d["type"], d["edid"].lower()) for d in pieces}
    files, mswp, mods = [], {}, {}
    for m in F4_MASTERS:
        p = Path(f4dir) / m
        if p.exists():
            files.append((m.lower(), p.read_bytes()))
    for m, b in files:
        tes4 = b[24:24 + struct.unpack_from("<I", b, 4)[0]]
        own = [v.rstrip(b"\0").decode("latin1").lower() for k, v in esp.subrecords(tes4) if k == "MAST"] + [m]

        def glob(fid):
            i = fid >> 24
            return (own[i] if i < len(own) else m, fid & 0xFFFFFF)
        for h, d in _all_records(b, "MSWP"):
            pairs, cur = {}, None
            for k, v in esp.subrecords(d):
                if k == "BNAM":
                    cur = _mat_key(v.rstrip(b"\0").decode("latin1"))
                elif k == "SNAM" and cur is not None:
                    pairs[cur] = [v.rstrip(b"\0").decode("latin1"), None]
                elif k == "CNAM" and cur in pairs:
                    pairs[cur][1] = struct.unpack("<f", v[:4])[0]
            mswp[glob(esp.form_id(h))] = {k: tuple(v) for k, v in pairs.items()}
        for t in sorted({t for t, _ in want}):
            for h, d in _all_records(b, t):
                sd = dict(esp.subrecords(d))
                e = sd.get("EDID", b"").rstrip(b"\0").decode("latin1").lower()
                if (t, e) in want and "MODS" in sd:
                    mods[e] = glob(struct.unpack("<I", sd["MODS"][:4])[0])
    return {e: mswp[g] for e, g in mods.items() if mswp.get(g)}


def furniture_use(f):
    """What a piece becomes: (New Vegas type, use) for F4 FURN data f, else None (stays a STAT)."""
    if not f:
        return None
    kw = f["kw"]
    if "WorkbenchCooking" in kw:
        return "ACTI", "campfire"
    if kw & {"AnimFurnWorkbenchWeapons", "WorkbenchChemlab"}:
        return "ACTI", "workbench"
    if "IsSleepFurniture" in kw:
        return "FURN", "sleep"
    if kw & SIT_KW:
        return "FURN", "sit"
    return None


def furniture_name(edid):
    e = edid.lower()
    return next((n for w, n in NAMES if w in e), "Seat")


def _heading(fx, fy):
    """New Vegas's marker heading (radians x 1000, 0 = +Y, clockwise) of the facing (fx, fy)."""
    return int(round((np.arctan2(fx, fy) % (2 * np.pi)) * 1000)) % 6283


def nv_markers(f, use, V):
    """New Vegas furniture markers [(type, x, y, z, heading)] for F4 FURN data f; V: the converted mesh's vertices."""
    out = []
    lo, hi = V.min(0), V.max(0)
    mid = (lo + hi) / 2
    for x, y, z, h, ent in f["seats"]:
        P = np.array([x, y])
        fw = np.array([np.sin(h), np.cos(h)])          # the seated actor's facing
        rt = np.array([np.cos(h), -np.sin(h)])         # its right
        if use == "sleep":
            ax = 1 if hi[1] - lo[1] >= hi[0] - lo[0] else 0
            span = hi[ax] - lo[ax]
            ends = [V[V[:, ax] <= lo[ax] + 0.2 * span], V[V[:, ax] >= hi[ax] - 0.2 * span]]
            tops = [e[:, 2].max() if len(e) else 0 for e in ends]
            u = np.zeros(2)
            u[ax] = 1.0 if tops[1] > tops[0] + 1.0 else (-1.0 if tops[0] > tops[1] + 1.0 else 1.0)  # towards the head
            s = np.array([u[1], -u[0]])
            floor = "AnimFurnFloorBedAnims" in f["kw"] or hi[2] - lo[2] < 20
            # a bed for two (the ground mattress): each sleeper gets in from its own side only
            sides = (s, -s) if len(f["seats"]) == 1 else ((s,) if float((P - mid[:2]) @ s) >= 0 else (-s,))
            for side in sides:
                face = -side
                left = np.array([-face[1], face[0]])
                head_left = float(u @ left) > 0
                if floor:
                    t = 3 if head_left else 4
                    M = P - face * FLOOR_ACROSS - u * FLOOR_HEAD[t]
                else:
                    t = 1 if head_left else 2
                    M = P - face * BED_ACROSS - u * BED_HEAD
                out.append((t, M[0], M[1], z, _heading(*face)))
            continue
        if "AnimFurnBarStool" in f["kw"]:
            left = -rt
            M = P - fw * STOOL_FWD - left * STOOL_LEFT
            out.append((15, M[0], M[1], z, _heading(*fw)))
            continue
        front, right, left = ent & 1, ent & 4, ent & 8
        if not (front or right or left):  # the picnic table's benches: in from the bench's outer end
            if float((P - mid[:2]) @ rt) >= 0:
                right = 1
            else:
                left = 1
        if front:
            M = P + fw * SIT_FRONT
            out.append((14, M[0], M[1], z, _heading(*-fw)))
        if left:
            M = P - rt * SIT_SIDE
            out.append((11, M[0], M[1], z, _heading(*rt)))
        if right:
            M = P + rt * SIT_SIDE
            out.append((12, M[0], M[1], z, _heading(*-rt)))
    return out[:30]


def add_furniture_markers(tpl, marks):
    """BSFurnitureMarker "FRN" on the root (an old one replaced), as New Vegas's furniture nifs have it."""
    from pyffi.formats.nif import NifFormat
    root = tpl.roots[0]
    root.set_extra_datas([e for e in root.get_extra_datas() if not isinstance(e, NifFormat.BSFurnitureMarker)])
    fm = NifFormat.BSFurnitureMarker()
    fm.name = b"FRN"
    fm.num_positions = len(marks)
    fm.positions.update_size()
    for p, (t, x, y, z, o) in zip(fm.positions, marks):
        p.offset.x, p.offset.y, p.offset.z = float(x), float(y), float(z)
        p.orientation = int(o)
        p.position_ref_1 = p.position_ref_2 = int(t)
    root.add_extra_data(fm)


_src_cache = {}


def own_records(esm, mod_index):
    """The mod's own records that aren't converted pieces: components, wires and the power light (components_esp), and the
    settlers, their greeting quest and the turrets when those modules are present (a missing one is skipped, not an error)."""
    out = components_esp.records(esm, mod_index)
    for m in (settlers_esp, greeting_esp, turrets_esp):
        if m is not None:
            if getattr(m, "esp", None) is None:
                m.esp = esp  # the module's own import of the shared writer failed: give it ours
            out += m.records(esm, mod_index)
    return out


def base_record(esm, mod_index, r):
    """The ESP record for a converted piece (a part's record dict: fid, edid, obnd, rel, and for furniture nvtype, use,
    mnam, name): a STAT, a FURN (ChairVault01L's record with our model, bounds, name and marker flags) or a crafting
    ACTI (New Vegas's own workbench or campfire, its script and name kept)."""
    kind = r.get("nvtype", "STAT")
    if kind == "DOOR":
        return door_nif.door_record(esm, esp, mod_index, r, r["sounds"], r["name"])
    src = {"STAT": s2.STAT_SRC, "FURN": FURN_SRC}.get(kind) or CRAFT_SRC[r["use"]]
    if (kind, src) not in _src_cache:
        _src_cache[kind, src] = esp.find_record(esm, kind, src)
    h, d = _src_cache[kind, src]
    subs = {"OBND": struct.pack("<6h", *r["obnd"]), "MODL": esp.zstr(r["rel"])}
    if kind == "FURN":
        subs.update(MNAM=struct.pack("<I", r["mnam"]), FULL=esp.zstr(r["name"]))
    elif kind == "ACTI":
        subs["SCRI"] = dict(esp.subrecords(d))["SCRI"]  # clone leaves scripts out; the recipe menu is the script
    return kind, esp.clone(kind, h, d, (mod_index << 24) | r["fid"], r["edid"], set_subs=subs)


COLS = ["fid", "edid", "f4edid", "type", "model", "recipe", "status", "shapes", "two_sided", "alpha", "collision", "convex",
        "size", "tris", "fault", "amount", "nvtype", "use", "markers", "hide"]

# Pieces converted but not to be built in New Vegas: pieces.tsv's hide column says why (the build menu leaves them out;
# the records and meshes stay, so form IDs don't move). Set by the merge, so changing it needs no conversion run.
HIDE_PREFIX = {
    "vrworkshopshared_attackmarker_": "F4 VR simulator attack marker (draws as a bare pyramid; spawns VR enemies in F4)",
}
HIDE = {
    "flagwallinstitute": "Institute flag: no place in New Vegas",
    "flagwallrailroad": "Railroad flag: no place in New Vegas",
    "flagwallminutemen01": "Minutemen flag: no place in New Vegas",
}


def hide_reason(f4edid):
    e = f4edid.lower()
    return HIDE.get(e) or next((v for k, v in HIDE_PREFIX.items() if e.startswith(k)), "")


def furniture(d, f4furn, V, rec, row):
    """Furniture for piece d (index json) with converted vertices V: fills the record dict (nvtype, use, and for FURN
    the marker flags and name) and the manifest row (nvtype, use, markers: type@x,y,heading per marker); returns the
    nif's markers for a FURN, else None."""
    row.update(nvtype="STAT", use="", markers="")
    if d["type"] != "FURN":
        return None
    f = f4furn.get(d["edid"].lower())
    u = furniture_use(f)
    if u is None:
        return None
    kind, use = u
    rec.update(nvtype=kind, use=use)
    row.update(nvtype=kind, use=use)
    if kind != "FURN":
        return None
    marks = nv_markers(f, use, V)
    rec.update(mnam=((1 << len(marks)) - 1) | (0x80000000 if use == "sleep" else 0x40000000),
               name=furniture_name(d["edid"]))
    row["markers"] = " ".join("%d@%.1f,%.1f,%d" % (t, x, y, o) for t, x, y, z, o in marks)
    return marks


def merge(data, work):
    outdir = data / "NVWorkshop"
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    records, snap, manifest, cols, connect, plan = [], [], [], None, [], {}
    for p in sorted(work.glob("part_*.json")):
        d = json.loads(p.read_text())
        cols = d["cols"] + [c for c in COLS if c not in d["cols"]]
        for r in d["records"]:
            records.append(base_record(esm, mod_index, r))
        snap += d["snap"]
        manifest += [dict(r, hide=hide_reason(r["f4edid"])) for r in d["manifest"]]
        connect += d.get("connect", [])
        for r in d["textures"]:
            have = plan.setdefault(r[0], r)
            if have[1].lower() != r[1].lower() or have[3:5] != r[3:5]:
                print("  two colour maps are called %s: %s, not %s" % (r[0], have[1:5], r[1:5]))
            have[2], have[5] = have[2] or r[2], r[5] if have[5] is None else have[5]
    (work / "textures.json").write_text(json.dumps(plan, indent=0))
    records += own_records(esm, mod_index)
    snap += turrets_esp.snap_lines() if turrets_esp else []
    (data / "NVWorkshop.esp").write_bytes(esp.plugin(records, author="NV Workshop"))
    (outdir / "snap.txt").write_text("\n".join(snap) + "\n")
    (outdir / "connect.txt").write_text(CONNECT_HEAD + "\n".join(connect) + "\n")
    (outdir / "pieces.tsv").write_text("\t".join(cols) + "\n" + "\n".join("\t".join(str(r.get(c, "")) for c in cols) for r in manifest) + "\n")
    print("merged: NVWorkshop.esp with %d records, %d manifest rows" % (len(records), len(manifest)))


def piece_ids(path):
    """piece_ids.tsv, one of our rulings: a piece's F4 EDID (lower case) -> its form id in NVWorkshop.esp, for good. The ids
    were the piece's place in the sorted list, so a build with one piece more or fewer (a new version of the mod, a file
    the player's Fallout 4 lacks) moved every id after it, and a save's built floors came back as other pieces (the
    review, 21 Dec). piece_ids.py adds new pieces at the end; without the file: the place in the list, as before."""
    if not path.exists():
        return {}
    rows = (l.split("\t") for l in path.read_text().splitlines() if l and not l.startswith("#"))
    return {e.lower(): int(f, 16) for f, e in rows}


def main():
    data, pdir = Path(sys.argv[1]), Path(sys.argv[2])
    only = set(sys.argv[sys.argv.index("--only") + 1].lower().split(",")) if "--only" in sys.argv else None
    limit = int(sys.argv[sys.argv.index("--limit") + 1]) if "--limit" in sys.argv else None
    # --range A B: convert pieces A..B-1 of the full list (form IDs stay 0x800 + their place in it) into
    # part_A.json beside PIECES_DIR; --merge then writes the plugin, snap.txt and pieces.tsv from all parts, and
    # textures.json (write_textures: --textures [--finish] --jobs N). --reuse: a piece
    # whose mesh is already written only gets its bounds and connect points read again (several parts run at once).
    rng = (int(sys.argv[sys.argv.index("--range") + 1]), int(sys.argv[sys.argv.index("--range") + 2])) if "--range" in sys.argv else None
    reuse = "--reuse" in sys.argv
    if "--merge" in sys.argv:
        return merge(data, pdir.parent)
    if "--textures" in sys.argv:
        return write_textures(data, pdir.parent, "--finish" in sys.argv, int(sys.argv[sys.argv.index("--jobs") + 1]))
    f4 = nv_own.F4Data(os.environ.get("F4DATA", str(Path.home() / "f4pa" / "game" / "Data")))
    nv = nv_own.Data(data)
    work = Path("/dev/shm" if os.path.isdir("/dev/shm") else tempfile.gettempdir()) / ("nvws_conv_%d" % os.getpid())  # one per process: parallel parts must not share src.nif
    work.mkdir(parents=True, exist_ok=True)
    atexit.register(shutil.rmtree, work, True)
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    f4furn = f4_furniture(os.environ.get("F4DATA", str(Path.home() / "f4pa" / "game" / "Data")))
    swaps = f4_swaps(os.environ.get("F4DATA", str(Path.home() / "f4pa" / "game" / "Data")),
                     [json.loads(p.read_text()) for p in pdir.glob("*.json")])
    pieces = sorted((json.loads(p.read_text()) for p in pdir.glob("*.json")), key=lambda d: d["edid"].lower())
    ids = piece_ids(pdir.parent / "piece_ids.tsv")
    calib = None
    if "--calib" in sys.argv:  # planted faults for the lanes' calibration (edid, fault, amount per line)
        byedid = {d["edid"].lower(): d for d in pieces}
        calib = [l.split("\t") for l in Path(sys.argv[sys.argv.index("--calib") + 1]).read_text().splitlines() if l.strip()]
        pieces = [dict(byedid[e.lower()], fault=f, amount=float(a)) for e, f, a in calib]
    if only:
        pieces = [d for d in pieces if d["edid"].lower() in only]
    if limit:
        pieces = pieces[:limit]
    outdir = data / "NVWorkshop"
    outdir.mkdir(exist_ok=True)
    if calib:
        (data / "textures/nvws_calib").mkdir(parents=True, exist_ok=True)
        blk = np.zeros((64, 64, 4), np.uint8)
        blk[:, :, :3] = 6
        blk[:, :, 3] = 255
        dds.save(blk, data / "textures/nvws_calib/black_d.dds", "DXT1")
    records, manifest, snap, connect = [], [], [], []
    tcache, plan = {}, []
    parts = []
    for n, d in enumerate(pieces):
        if rng and not (rng[0] <= n < rng[1]):
            continue
        fid = ids.get(d["edid"].lower(), 0) if ids else FORM_BASE + n
        if not fid:
            print("[%d/%d] %s: no form id of its own in piece_ids.tsv (piece_ids.py adds it): left out" % (n + 1, len(pieces), d["edid"]))
            continue
        edid = "NVWS" + d["edid"].replace("workshop_", "")[:40] + ("_C%d" % n if calib else "")
        mesh = "Meshes\\" + d["model"]
        row = dict(fid="%06X" % fid, edid=edid, f4edid=d["edid"], type=d["type"], model=d["model"], recipe=d.get("recipe", ""),
                   fault=d.get("fault", ""), amount=d.get("amount", ""))
        fault, amt = d.get("fault"), d.get("amount", 0)
        print("[%d/%d] %s %s" % (n + 1, len(pieces), edid, mesh), flush=True)
        if d["edid"].lower() in SKIP:
            row.update(status="skipped: " + SKIP[d["edid"].lower()])
            manifest.append(row)
            print("  skipped:", SKIP[d["edid"].lower()])
            continue
        try:
            rel = ("nvws_calib\\%s.nif" if calib else "nvws\\%s.nif") % edid.lower()
            out = data / "meshes" / rel.replace("\\", "/")
            if reuse and out.exists() and d["type"] != "DOOR":  # a door's record needs its model's keys read
                (work / "src.nif").write_bytes(f4.read(mesh))
                shapes, nodes = f4nif.read(work / "src.nif")
                drop = DROP_NODES.get(d["edid"].lower(), {})
                marker = d["model"].lower().startswith("markers\\")
                drawn = [sh for sh in shapes if sh.tris is not None and len(sh.tris) and not any(n in drop for n in sh.path)
                         and (marker or not sh.name.startswith("EditorMarker"))]
                V = np.vstack([sh.V for sh in drawn]).astype(float)
                lo, hi = V.min(0), V.max(0)
                row.update(status="ok", collision="reused", size="%.0fx%.0fx%.0f" % tuple(hi - lo))
                obnd6 = [int(np.clip(np.floor(c), -32768, 32767)) for c in lo] + [int(np.clip(np.ceil(c), -32768, 32767)) for c in hi]
                rec = dict(fid=fid, edid=edid, obnd=obnd6, rel=rel)
                furn = furniture(d, f4furn, V, rec, row)
                if furn is not None:  # the mesh as written, with this run's markers
                    tpl = fnvnif.load(str(out))
                    add_furniture_markers(tpl, furn)
                    fnvnif.write(tpl, out)
                parts.append(rec)
                records.append(base_record(esm, mod_index, rec))
                snap.append("%X @bounds %.2f %.2f %.2f %.2f %.2f %.2f" % (fid, *lo, *hi))
                snap.extend(cp_lines(fid, d))
                connect.extend(connect_points(work / "src.nif", nodes, fid))
                connect.extend(junk_points(d["edid"], V, fid))
                manifest.append(row)
                continue
            (work / "src.nif").write_bytes(f4.read(mesh))
            (work / "tpl.nif").write_bytes(nv.read(s2.TEMPLATE))
            shapes, nodes = f4nif.read(work / "src.nif")
            tpl = fnvnif.load(str(work / "tpl.nif"))
            fnvnif.drop_shapes(tpl, deep=True)
            allv, allt, off, nshape, ntwo, alphas = [], [], 0, 0, 0, []
            # a door (13 Dec): its moving nodes' triangles go under those nodes in their own space, with their own
            # collision; allv/allt keep the frame (the root's collision), boundv every vertex (bounds, snap points)
            anim = None
            if d["type"] == "DOOR":
                try:
                    anim = door_nif.f4_anim(work / "src.nif")
                except Exception as x:
                    print("  door: F4's Open/Close not read (%s): a static" % x)
                if anim is not None and not all(n in nodes for n in anim["nodes"]):
                    print("  door: moving nodes %s not all found: a static" % sorted(anim["nodes"]))
                    anim = None
            leaf_shapes, leaf_v, leaf_t, boundv = {}, {}, {}, []
            drop = DROP_NODES.get(d["edid"].lower(), {})
            # an F4 marker model (Markers\..., the wire's spline end marker): its shapes become New Vegas editor
            # markers, hidden in game, and the piece gets no collision
            marker = d["model"].lower().startswith("markers\\")
            ndrop = 0
            if fault == "missing_part":  # drop the shape with the most triangles (or the share amt of them)
                drawn = [sh for sh in shapes if sh.tris is not None and len(sh.tris)]
                if len(drawn) > 1:
                    big = max(drawn, key=lambda sh: len(sh.tris))
                    shapes = [sh for sh in shapes if sh is not big]
                else:
                    sh = drawn[0]
                    cen = sh.V[sh.tris].mean(1)
                    ax = int(np.argmax(sh.V.max(0) - sh.V.min(0)))
                    sh.tris = sh.tris[cen[:, ax] < np.percentile(cen[:, ax], 100 - amt * 100)]
            for sh in shapes:
                if sh.tris is None or not len(sh.tris):
                    continue
                if any(n in drop for n in sh.path):
                    ndrop += 1
                    continue
                if marker:
                    nv_marker(tpl, nv, sh, nshape)
                    allv.append(sh.V)
                    allt.append(np.asarray(sh.tris) + off)
                    off += len(sh.V)
                    nshape += 1
                    continue
                # F4's own editor markers (765 EditorMarker shapes in 132 pieces: flora, doors, the teleporter's
                # parts) are left out; New Vegas would hide them too, but only with BSXFlags 0x20 on the root
                if sh.name.startswith("EditorMarker") or not (sh.material or any(sh.textures)):
                    continue
                got = textures(f4, sh, tcache, plan, swaps.get(d["edid"].lower()))
                if got is None:
                    continue  # no diffuse texture: an effect or marker shape
                texs, am, two = got
                if fault == "pink":
                    texs = ["textures\\nvws\\missing_%d_d.dds" % n] + texs[1:]
                elif fault == "black":
                    texs = ["textures\\nvws_calib\\black_d.dds"] + texs[1:]
                if fault == "spike":
                    sh.V = sh.V.copy()
                    sh.V[len(sh.V) // 2] += np.array([0.0, 0.0, amt])
                elif fault == "float":
                    sh.V = sh.V + np.array([0.0, 0.0, amt])
                elif fault == "flip":
                    sh.tris = sh.tris[:, ::-1].copy()
                    two = False
                tn = door_nif.tri_nodes(sh, anim["nodes"]) if anim else np.array([None] * len(sh.tris), dtype=object)
                frame = np.array([t is None for t in tn], bool)
                tris_all = np.asarray(sh.tris)
                if frame.any():
                    shp = fnvnif.add_part(tpl, {"name": sh.name, "V": sh.V, "N": sh.N, "UV": sh.UV, "tris": tris_all[frame],
                                                "weights": None, "textures": texs, "alpha": False, "double_sided": two})
                    if am:
                        nv_alpha(shp, am)
                    # the collision samples every vertex it is given (surface_points), so a shape split between the
                    # frame and a leaf gives each only the vertices its own triangles use (13 Dec, door_test: the picket
                    # gate's one shape put the gate's vertices in the fixed collision, a wall across the open gate)
                    cv, ct = door_nif.used(sh.V, tris_all[frame]) if not frame.all() else (sh.V, tris_all[frame])
                    allv.append(cv)
                    allt.append(ct + off)
                    off += len(cv)
                for hn in sorted({t for t in tn if t is not None}):
                    R, t0 = nodes[hn].R, nodes[hn].t
                    Vl, Nl = (sh.V - t0) @ R, sh.N @ R  # model space -> the node's own (model = R v + t)
                    sel = tris_all[tn == hn]
                    shp = fnvnif.add_part(tpl, {"name": sh.name, "V": Vl, "N": Nl, "UV": sh.UV, "tris": sel,
                                                "weights": None, "textures": texs, "alpha": False, "double_sided": two})
                    if am:
                        nv_alpha(shp, am)
                    leaf_shapes.setdefault(hn, []).append(shp)
                    lo_ = sum(len(v) for v in leaf_v.get(hn, []))
                    cv, ct = door_nif.used(Vl, sel)
                    leaf_v.setdefault(hn, []).append(cv)
                    leaf_t.setdefault(hn, []).append(ct + lo_)
                if am:
                    alphas.append(("decal" if am[5] else "") + ("test%d" % am[2] if am[0] else "") + ("blend" if am[1] else ""))
                boundv.append(sh.V)
                nshape += 1
                ntwo += two
            if not allv and not leaf_v:
                raise ValueError("no drawable shapes")
            if marker:
                V, T = np.vstack(allv).astype(float), np.vstack(allt)
                marker_root(tpl)
                kind, ncol = "none (marker)", 0
            elif allv and not anim and f4_solid(d["model"], pdir.parent / "f4cache"):
                V, T = np.vstack(allv).astype(float), np.vstack(allt)
                kind, ncol = F4_COLLISION, fnvnif.boxes_collision(tpl, [tuple(V.min(0)) + tuple(V.max(0))])
            elif allv:
                V, T = np.vstack(allv).astype(float), np.vstack(allt)
                kind, col = collision(V, T, d["edid"])
                if kind.startswith("stair"):
                    ncol = s2.hulls_collision(tpl, col)
                else:
                    groups = nav_groups(col)
                    ncol = fnvnif.boxes_collision(tpl, groups[0])
                    if len(groups) > 1:
                        nav_parts(tpl, work / "tpl.nif", groups)
                        ncol = len(col)
                        kind += " nav%d" % len(groups)
            else:  # a door that is all leaf: no frame, so no collision on the root
                V, T = np.zeros((0, 3)), np.zeros((0, 3), int)
                tpl.roots[0].collision_object = None
                kind, ncol = "none (leaf only)", 0
            if anim:
                leaf_boxes, ntag = {}, []
                for hn in leaf_v:
                    Vl, Tl = np.vstack(leaf_v[hn]).astype(float), np.vstack(leaf_t[hn])
                    tag, leaf_boxes[hn] = box_collision(Vl, Tl)
                    ntag.append("%s %s x%d" % (hn, tag, len(leaf_boxes[hn])))
                nh = door_nif.build(tpl, nv, anim, {n: (nodes[n].R, nodes[n].t) for n in anim["nodes"]}, leaf_shapes,
                                    leaf_boxes)
                kind += " +door(%s)" % ", ".join(ntag)
                ncol += sum(len(b) for b in leaf_boxes.values())
                print("  door: %d moving nodes (%s), F4 sound %s" % (nh, ", ".join(ntag), anim["sound"] or "-"))
            s2.set_layer(tpl, s2.ANIMSTATIC)
            Vall = np.vstack(boundv).astype(float) if boundv else V
            lo, hi = Vall.min(0), Vall.max(0)
            obnd6 = [int(np.clip(np.floor(c), -32768, 32767)) for c in lo] + [int(np.clip(np.ceil(c), -32768, 32767)) for c in hi]
            rec = dict(fid=fid, edid=edid, obnd=obnd6, rel=rel)
            furn = furniture(dict(d, type="STAT") if marker or calib else d, f4furn, Vall, rec, row)
            if furn is not None:
                add_furniture_markers(tpl, furn)
            if anim:
                rec.update(nvtype="DOOR", sounds=list(door_nif.sounds_for(d["edid"], anim["sound"])),
                           name="Gate" if "gate" in d["edid"].lower() else "Door")
                row.update(nvtype="DOOR")
            out.parent.mkdir(parents=True, exist_ok=True)
            fnvnif.write(tpl, out)
            if anim:
                print("  door: read back: %s" % door_nif.check(out))
            parts.append(rec)
            records.append(base_record(esm, mod_index, rec))
            snap.append("%X @bounds %.2f %.2f %.2f %.2f %.2f %.2f" % (fid, *lo, *hi))
            snap.extend(cp_lines(fid, d))
            connect.extend(connect_points(work / "src.nif", nodes, fid))
            connect.extend(junk_points(d["edid"], Vall, fid))
            if ndrop:
                print("  left out %d shapes under %s" % (ndrop, ", ".join(drop)))
            row.update(status="ok", shapes=nshape, two_sided=ntwo, alpha=",".join(sorted(set(alphas))), collision=kind, convex=ncol,
                       size="%.0fx%.0fx%.0f" % tuple(hi - lo), tris=sum(len(t) for t in allt) + sum(len(t) for v in leaf_t.values() for t in v))
            print("  %d shapes (%d two-sided, %d alpha %s), %d tris, %s x%d, size %s" % (nshape, ntwo, len(alphas), row["alpha"], len(T), kind, ncol, row["size"]), flush=True)
        except Exception as x:
            row.update(status="failed: %s" % str(x)[:160])
            print("  FAILED", x)
            traceback.print_exc(limit=2)
        manifest.append(row)
    cols = COLS
    if rng:
        (pdir.parent / ("part_%04d.json" % rng[0])).write_text(json.dumps(dict(records=parts, snap=snap, manifest=manifest, cols=cols,
                                                                               connect=connect, textures=plan)))
        print("wrote part %d..%d: %d of %d converted" % (rng[0], rng[1], sum(r["status"] == "ok" for r in manifest), len(manifest)))
        return
    tag = "calib_" if calib else ""
    if not calib:
        records += own_records(esm, mod_index)
        snap += turrets_esp.snap_lines() if turrets_esp else []
    (data / ("NVWorkshopCalib.esp" if calib else "NVWorkshop.esp")).write_bytes(esp.plugin(records, author="NV Workshop"))
    (outdir / (tag + "snap.txt")).write_text("\n".join(snap) + "\n")
    (outdir / (tag + "connect.txt")).write_text(CONNECT_HEAD + "\n".join(connect) + "\n")
    cols = COLS
    (outdir / (tag + "pieces.tsv")).write_text("\t".join(cols) + "\n" + "\n".join("\t".join(str(r.get(c, "")) for c in cols) for r in manifest) + "\n")
    ok = sum(r["status"] == "ok" for r in manifest)
    print("wrote NVWorkshop.esp: %d of %d pieces converted" % (ok, len(manifest)))


if __name__ == "__main__":
    main()
