#!/usr/bin/env python3
"""nv_retex.py DATA VANILLA_DATA TEXINDEX [--only EDID,...] [--dry] [--log OUT.tsv]: puts New Vegas's own textures on the
converted pieces' generic surfaces (step 3, class B; 17 Dec). Runs with pyffi, after the
converter (convfix/out/Data) and (firstrun/build.py's nvassets step).

For each shape of meshes\\nvws\\*.nif whose colour map is one of the Fallout 4 surface materials in MAP (shack planks,
corrugated roofing, plywood, sheet metal...), the shape gets:
  - the New Vegas texture MAP names and every other slot of New Vegas's own texture set for it (its normal map, whose
    alpha is the specular, and any environment map and mask), the shader flags, material (glossiness, specular) and
    alpha property of a vanilla shape that uses that texture: New Vegas's own settings for it;
  - its UVs scaled about the origin so the texture lies at New Vegas's own density (world units per texture repeat,
    the median over the vanilla shapes that use it), F4's layout kept (the planks run the way F4's do). rot90 turns the
    layout a quarter where the two textures' grain runs the other way.
MAP holds textures that tile over their whole area, and SHEET, one quarter of an atlas: a shape on it is cut where the sheet
repeats, each piece then laid on that quarter (UNITS a repeat). A texture
packs replace is then drawn on our pieces: nothing is copied into textures\\nvws\\. TEXINDEX is nv_texindex.py's table.
Idempotent: a shape already on a New Vegas texture is left as it is. The log (TSV) lists piece, shape, F4 texture,
New Vegas texture, scale. Game-derived output; the script and its table are not.
"""
import io
import statistics
import sys
from pathlib import Path

import numpy as np

import crew  # noqa: E402
import nv_own  # noqa: E402
from pyffi.formats.nif import NifFormat  # noqa: E402

# The sheet metal (the creator's pick, 24 Dec, of seven looks in game: metal_look.py): Megaton's grey corrugated sheet, the upper
# left quarter of its texture, and plain steel for the frames. corrugatedmetal01, there before, is rust with flaking yellow paint
# ("they look like yellow"). As picked: no specular (their own New Vegas meshes have it), at these units a repeat.
SHEET = "textures\\architecture\\megaton\\metalscrapshingles06.dds"
STEEL = "textures\\clutter\\office\\metalbox01.dds"
REGION = {SHEET: (0.004, 0.004, 0.49, 0.49)}   # a few texels in from the quarter's edges: its neighbours stay out of the small mips
UNITS = {SHEET: 256.0, STEEL: 140.0}           # world units a repeat (the region's), not the vanilla meshes' median
# the medians where the DLCs' meshes count too: numbers, so that a player without the DLCs gets the same (chain link was half as wide again)
MEDIAN = {"textures\\architecture\\goodsprings\\nv_storeglass.dds": 92.5323178760807,
          "textures\\architecture\\megaton\\clothdrapescrap01.dds": 162.17454883845448,
          "textures\\architecture\\urban\\chainlinkfence01.dds": 216.08641352750638}

# F4 colour map (the converter's textures\nvws\<base>_d.dds) -> (New Vegas texture, rot90). Chosen by eye from the
# vanilla textures New Vegas's own meshes use (nv_texindex), whole-tile ones only; the uses are its count of meshes.
MAP = {
    "shackplanks01": ("textures\\dungeons\\office\\offwood01.dds", False),             # horizontal boards (49 uses)
    "shackwoodtile01": ("textures\\architecture\\wood shack\\boards.dds", False),      # vertical boards (13: Primm, the train station)
    "shackroof01": (SHEET, False),
    "shackmetal01": (SHEET, False),
    "shackplywood01": ("textures\\furniture\\shelveswooden01.dds", False),             # painted plywood (21)
    "shackplywood02": ("textures\\furniture\\shelveswooden01.dds", False),
    "shackplywood03": ("textures\\furniture\\shelveswooden01.dds", False),
    "shackmetalframing01": (STEEL, False),  # (Megaton's scrap
    # beams, metalscrapbeams01, are a strip atlas New Vegas draws alpha-blended: wrong for solid framing)
    "bldwallstain01": (SHEET, False),  # the metal shacks' inner wall
    "wrhsmetalcorgyellow01": (SHEET, False),
    "concrete02": ("textures\\dungeons\\office\\offrmconcrete01.dds", False),               # plain concrete (69)
    "diamondbrickcinder01": ("textures\\architecture\\westside\\craftsmanbricks.dds", False),  # Westside's bricks (4)
}


def zs(b):
    return b.decode("latin1") if isinstance(b, bytes) else str(b)


def geom_shapes(data):
    for root in data.roots:
        for b in root.tree():
            if isinstance(b, (NifFormat.NiTriShape, NifFormat.NiTriStrips)) and b.data:
                yield b


def lighting(shape):
    for p in list(shape.properties) + list(getattr(shape, "bs_properties", [])):
        if isinstance(p, NifFormat.BSShaderPPLightingProperty):
            return p
    return None


def prop(shape, cls):
    return next((p for p in shape.properties if isinstance(p, cls)), None)


def density(shape, scale=1.0):
    """world units per UV unit: sqrt(3D area / UV area) over the shape's triangles"""
    d = shape.data
    if not len(d.uv_sets) or len(d.uv_sets[0]) != d.num_vertices:
        return None
    V = np.array([[v.x, v.y, v.z] for v in d.vertices]) * scale
    UV = np.array([[t.u, t.v] for t in d.uv_sets[0]])
    T = np.array(d.get_triangles())
    if not len(T):
        return None
    a3 = np.linalg.norm(np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]]), axis=1)
    e1, e2 = UV[T[:, 1]] - UV[T[:, 0]], UV[T[:, 2]] - UV[T[:, 0]]
    au = np.abs(e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0])
    ok = au > 1e-9
    if a3[ok].sum() <= 0 or au[ok].sum() <= 0:
        return None
    return float(np.sqrt(a3[ok].sum() / au[ok].sum()))


def world_scale(block, root):
    s, node = 1.0, block
    parents = {id(c): n for n in root.tree() if isinstance(n, NifFormat.NiNode) for c in n.children if c}
    while node is not None:
        s *= float(node.scale or 1.0)
        node = parents.get(id(node))
    return s


class NVLook:
    """New Vegas's own settings and density for one texture, from the vanilla meshes that use it."""

    def __init__(self, tex, nv, index, max_meshes=12):
        self.tex = tex
        users = [m for m, ts in index.items() if tex in ts and "\\lod\\" not in m and not m.endswith("_lod.nif")
                 and not m.startswith(("meshes\\dlc0", "meshes\\dlcanch", "meshes\\dlcpitt"))]
        dens, sample = [], None
        for m in users[:max_meshes]:
            try:
                data = NifFormat.Data()
                data.read(io.BytesIO(nv.read(m)))
            except Exception:  # noqa: BLE001
                continue
            for root in data.roots:
                for sh in geom_shapes(type("D", (), {"roots": [root]})()):
                    lp = lighting(sh)
                    if not lp or not lp.texture_set or zs(lp.texture_set.textures[0]).lower().replace("/", "\\") \
                            .removeprefix("data\\") not in (tex, tex.removeprefix("textures\\")):
                        continue
                    dd = density(sh, world_scale(sh, root))
                    if dd:
                        dens.append(dd)
                    if sample is None:
                        sample = (lp, prop(sh, NifFormat.NiMaterialProperty),
                                  prop(sh, NifFormat.NiAlphaProperty))
                        self.sample = m
        if not dens:
            raise ValueError("%s: no vanilla shape found to measure" % tex)
        self.density = MEDIAN.get(tex) or statistics.median(dens)
        self.n = len(dens)
        lp, mat, alpha = sample
        self.textures = [zs(t) for t in lp.texture_set.textures]
        self.flags = {a.name: getattr(lp.shader_flags, a.name) for a in lp.shader_flags._get_filtered_attribute_list()}
        self.shader_type = lp.shader_type
        self.env_scale = lp.envmap_scale
        self.mat = None if mat is None else (mat.glossiness, (mat.specular_color.r, mat.specular_color.g,
                                                               mat.specular_color.b), mat.alpha)
        self.alpha = None if alpha is None else (int(alpha.flags), int(alpha.threshold))

    def as_picked(self):
        """SHEET and STEEL as the creator picked them. Not in __init__: nv_repaint.py's metal pieces use STEEL as New Vegas has it"""
        if self.tex in UNITS:
            self.density = UNITS[self.tex]
            self.flags["sf_specular"] = 0
            self.mat = (10.0, (0.0, 0.0, 0.0), 1.0)
        return self


def cut(P, UV, T, ax):
    """every triangle cut where UV[ax] crosses a whole number. P: what goes with a vertex (place, normal, colour), split as the UV
    is. A cut edge gets one new vertex, shared by the triangles on both of its sides."""
    P, UV, out, made = list(P), list(UV), [], {}

    def on(a, b, k):
        if (min(a, b), max(a, b), k) not in made:
            f = (k - UV[a][ax]) / (UV[b][ax] - UV[a][ax])
            P.append(P[a] + (P[b] - P[a]) * f)
            t = UV[a] + (UV[b] - UV[a]) * f
            t[ax] = k
            UV.append(t)
            made[min(a, b), max(a, b), k] = len(P) - 1
        return made[min(a, b), max(a, b), k]
    todo = [tuple(t) for t in T]
    while todo:
        t = todo.pop()
        u = [UV[i][ax] for i in t]
        k = np.floor(min(u) + 1e-5) + 1
        if max(u) <= k + 1e-5:
            out.append(t)
            continue
        up = [x > k + 1e-5 for x in u]
        i = next(n for n in range(3) if up.count(up[n]) == 1)   # the corner alone on its side of the line
        a, b, c = t[i], t[(i + 1) % 3], t[(i + 2) % 3]
        p = b if abs(UV[b][ax] - k) <= 1e-5 else on(a, b, k)
        q = c if abs(UV[c][ax] - k) <= 1e-5 else on(a, c, k)
        if p == b and q == c:      # only touches the line
            out.append(t)
            continue
        if p == a or q == a:       # (never: a is off the line)
            raise ValueError("cut at a corner")
        todo.append((a, p, q))
        if p != b:
            todo.append((p, b, c))
        if q != c:
            todo.append((p, c, q))
    return np.array(P), np.array(UV), np.array(out, int)


def onto_region(d, UV, region):
    """the shape's data laid on one region of an atlas: cut at the repeats, each repeat's vertices its own"""
    T = np.array(d.get_triangles(), int)
    V = np.array([[v.x, v.y, v.z] for v in d.vertices])
    Nn = np.array([[v.x, v.y, v.z] for v in d.normals])
    C = np.array([[q.r, q.g, q.b, q.a] for q in d.vertex_colors]) if d.has_vertex_colors else np.zeros((len(V), 0))
    P = np.hstack([V, Nn, C])
    UV = UV - UV.min(0) + 1e-3
    for ax in (0, 1):
        P, UV, T = cut(P, UV, T, ax)
    tile = np.floor(UV[T].mean(1))
    key, inv = np.unique(np.hstack([T.reshape(-1, 1), np.repeat(tile, 3, 0)]).astype(int), axis=0, return_inverse=True)
    if len(key) > 65000:
        raise ValueError("%d vertices" % len(key))
    r = np.array(region)
    UV = r[:2] + np.clip(UV[key[:, 0]] - key[:, 1:], 0, 1) * (r[2:] - r[:2])
    P, T = P[key[:, 0]], inv.reshape(-1, 3)
    d.num_vertices = len(P)
    for f in (d.vertices, d.normals, d.uv_sets) + ((d.vertex_colors,) if C.shape[1] else ()):
        f.update_size()
    for i, p in enumerate(P):
        n = p[3:6] / max(np.linalg.norm(p[3:6]), 1e-9)
        d.vertices[i].x, d.vertices[i].y, d.vertices[i].z = map(float, p[:3])
        d.normals[i].x, d.normals[i].y, d.normals[i].z = map(float, n)
        d.uv_sets[0][i].u, d.uv_sets[0][i].v = map(float, UV[i])
        if C.shape[1]:
            q = d.vertex_colors[i]
            q.r, q.g, q.b, q.a = map(float, p[6:])
    d.set_triangles([tuple(map(int, t)) for t in T])


def apply(path, looks, log, piece, dry=False):
    data = NifFormat.Data()
    with open(path, "rb") as f:
        data.read(f)
    changed = 0
    for sh in geom_shapes(data):
        lp = lighting(sh)
        if not lp or not lp.texture_set:
            continue
        cur = zs(lp.texture_set.textures[0]).lower().replace("/", "\\")
        base = cur.rsplit("\\", 1)[-1].removesuffix(".dds").removesuffix("_d")
        if "\\nvws\\" not in cur or base not in MAP:
            continue
        tex, rot = MAP[base]
        look = looks[tex]
        d0 = density(sh)
        if not d0:
            continue
        k = d0 / look.density
        uv = sh.data.uv_sets[0]
        for t in uv:
            u, v = (t.v, -t.u) if rot else (t.u, t.v)
            t.u, t.v = u * k, v * k
        if tex in REGION:
            onto_region(sh.data, np.array([[t.u, t.v] for t in uv]), REGION[tex])
        ts = lp.texture_set
        for i in range(ts.num_textures):
            ts.textures[i] = look.textures[i].encode() if i < len(look.textures) else b""
        for name, v in look.flags.items():
            setattr(lp.shader_flags, name, v)
        lp.shader_type = look.shader_type
        lp.envmap_scale = look.env_scale
        mat = prop(sh, NifFormat.NiMaterialProperty)
        if mat is not None and look.mat is not None:
            mat.glossiness = look.mat[0]
            mat.specular_color.r, mat.specular_color.g, mat.specular_color.b = look.mat[1]
            mat.alpha = look.mat[2]
        ap = prop(sh, NifFormat.NiAlphaProperty)
        if look.alpha is None and ap is not None:
            sh.remove_property(ap)
        elif look.alpha is not None:
            if ap is None:
                ap = NifFormat.NiAlphaProperty()
                sh.add_property(ap)
            ap.flags, ap.threshold = look.alpha
        sh.update_tangent_space(as_extra=False)
        changed += 1
        log.append((piece, zs(sh.name), cur, tex, "%.3f" % k))
    if changed and not dry:
        with open(path, "wb") as f:
            data.write(f)
    return changed


_ARGS = None


def _init(*args):
    global _ARGS
    _ARGS = args


def one(path):
    """a worker's piece: (changed shapes, its log rows, an error)"""
    looks, dry = _ARGS
    log = []
    try:
        return apply(path, looks, log, path.stem, dry), log, None
    except Exception as e:  # noqa: BLE001
        return 0, log, "%s: %s" % (path.name, e)


def pieces(data_dir, only):
    return [p for p in sorted((data_dir / "meshes" / "nvws").glob("*.nif")) if not only or p.stem.lower() in only]


def main():
    a = sys.argv[1:]
    data_dir, van_dir, index_path = Path(a[0]), a[1], a[2]
    only = set(a[a.index("--only") + 1].lower().split(",")) if "--only" in a else None
    dry = "--dry" in a
    out_log = a[a.index("--log") + 1] if "--log" in a else None
    index = {}
    for line in open(index_path):
        m, ts = line.rstrip("\n").split("\t")
        index[m] = set(ts.split(",")) if ts else set()
    nv = nv_own.Data(van_dir)
    jobs = int(a[a.index("--jobs") + 1]) if "--jobs" in a else 1
    looks = {}
    for tex in sorted({t for t, _ in MAP.values()}):
        looks[tex] = NVLook(tex, nv, index).as_picked()
        lk = looks[tex]
        print("%s: %d vanilla shapes (e.g. %s), %.1f units a repeat, slots %s, flags %s, alpha %s, material %s"
              % (tex, lk.n, lk.sample, lk.density, [t for t in lk.textures if t],
                 "+".join(k[3:] for k, v in lk.flags.items() if v), lk.alpha, lk.mat),
              flush=True)
    with crew.pool(jobs, _init, (looks, dry), crew.FORK) as workers:
        got = workers.map(one, pieces(data_dir, only), 4)
    log, bad = [r for _n, rows, _e in got for r in rows], [e for _n, _rows, e in got if e]
    print("nv_retex: %d shapes in %d pieces%s" % (len(log), sum(n > 0 for n, _rows, _e in got), " (dry run)" if dry else ""))
    if bad:
        sys.exit("nv_retex: " + "; ".join(bad))
    if out_log:
        with open(out_log, "w") as f:
            f.write("piece\tshape\tf4_texture\tnv_texture\tuv_scale\n")
            for r in log:
                f.write("\t".join(r) + "\n")


if __name__ == "__main__":
    main()
