#!/usr/bin/env python3
"""ghost_esp.py DATA [--jobs N] [--only EDID,EDID] [--test]: every piece's highlight and its see-through copy, for these uses:
- the piece under the crosshair in build mode wears its highlight (plugin/ws_ghost.inc puts it on);
- one of New Vegas's own things the player can scrap, under it, too (v<base id>.nif, the highlight alone);
- bar.nif, one line a unit long and wide: the plugin stretches twelve into a box round a thing that has no highlight (another
  mod's own mesh in New Vegas's place);
- where a piece was destroyed (the creator, 24 Dec), its see-through copy stands until it is rebuilt or cleared.

Both were thin green lines along the edges until 26 Dec. The creator: "the green outline for the turrets looks pretty bad, as
well as the walls. Like they should be some kind of essentially replica, like invisible, transparent replica of the thing that
you could be repairing". So:
- <piece id>_f.nif, the copy: the piece's own mesh and textures, see-through (GHOST_ALPHA), no collision, nothing that moves;
- <piece id>.nif, the highlight: the piece's own shape as a thin shell just off its surface, one even green, faint where it is
  seen straight on and stronger towards its rims, as Fallout 4 lights the piece under the crosshair.
Why a shell of our own: an effect shader (outline_esp.py) draws the piece's own triangles a second time, at the same depth. Under
a renderer that jitters its frames (the ray tracing game, 24 Dec) the two passes win and lose by turns and the highlight
flickers all over the piece. The shell stands off the surface and is drawn once.

And a STAT in NVWorkshop.esp, the copy, at 0xE000 | (the piece's id & 0xFFF): pieces 800..CFF, turrets D000.. A mesh the shell
can't be made of (over 65,535 points) gets the lines still: its sharp edges (faces meeting at over 40 degrees, and open rims),
straight runs joined, near doubles dropped, the longest MAX_EDGES; one with few of them its bounding box's.
"""
import io
import math
import os
import re
import struct
import sys
from pathlib import Path

for p in (os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[1] / "f4conv")):
    if p and p not in sys.path:
        sys.path.insert(0, p)
import numpy as np  # noqa: E402
import crew  # noqa: E402
import nv_own  # noqa: E402
import esp  # noqa: E402  (the shared converter's plugin writer; read-only use)
from border_esp import read_plugin, STAT_SRC, TEMPLATE  # noqa: E402

RANGE = (0xE000, 0xF000)
TEXTURE, BAD = "nvws\\border\\lines.dds", "nvws\\border\\linesbad.dds"
SCRAP = "nvws\\border\\linesscrap.dds"  # the world's scrap under the crosshair: Fallout 4's 1.0, 0.843, 0 (0x1402077d0)
COLOURS = {TEXTURE: (100, 230, 110, 0.45), BAD: (255, 60, 40, 0.75), SCRAP: (255, 215, 0, 0.45)}  # (a box's edges wear two coats: ws_ghost.inc)
# the shell's: green, red where a carried piece can't go, yellow for the world's scrap (the same three the lines have)
SHELL, SHELL_BAD, SHELL_SCRAP = "nvws\\border\\shell.dds", "nvws\\border\\shellbad.dds", "nvws\\border\\shellscrap.dds"
SHELLS = {TEXTURE: SHELL, BAD: SHELL_BAD, SCRAP: SHELL_SCRAP}
COLOURS.update({SHELL: (100, 230, 110, 0.55), SHELL_BAD: (255, 60, 40, 0.65), SHELL_SCRAP: (255, 215, 0, 0.55)})
RIM = (0.95, 0.15, 0.30, 1.0)  # the shell's share of that by the angle it is seen at: at this cosine and over, at this and under; the shares
GHOST_ALPHA = 0.45  # how solid the see-through copy is
SHARP = math.cos(math.radians(40.0))
MAX_EDGES = 160


def triangles(path_or_bytes):
    """every drawn triangle of a NIF, in model space: (n, 3, 3)"""
    from pyffi.formats.nif import NifFormat
    d = NifFormat.Data()
    d.read(io.BytesIO(path_or_bytes) if isinstance(path_or_bytes, bytes) else open(path_or_bytes, "rb"))
    root, out = d.roots[0], []

    def walk(b, M):
        if b is None or b.name in (b"EditorMarker",) or (getattr(b, "flags", 0) & 1):
            return
        L = np.array([[b.rotation.m_11, b.rotation.m_12, b.rotation.m_13], [b.rotation.m_21, b.rotation.m_22, b.rotation.m_23],
                      [b.rotation.m_31, b.rotation.m_32, b.rotation.m_33]]) * b.scale
        t = np.array([b.translation.x, b.translation.y, b.translation.z])
        R, T = (L @ M[0], t @ M[0] + M[1]) if b is not root else (np.eye(3), np.zeros(3))
        if isinstance(b, NifFormat.NiTriBasedGeom) and b.data and b.data.num_vertices:
            V = np.array([[v.x, v.y, v.z] for v in b.data.vertices]) @ R + T
            F = np.array(b.data.get_triangles(), int).reshape(-1, 3)
            if len(F):
                out.append(V[F])
        for c in getattr(b, "children", []) or []:
            walk(c, (R, T))
    walk(root, (np.eye(3), np.zeros(3)))
    return np.concatenate(out) if out else np.zeros((0, 3, 3))


def edges(tri):
    """[(p0, p1, out)]: the lines, each with the way off the surface"""
    lo, hi = tri.reshape(-1, 3).min(0), tri.reshape(-1, 3).max(0)
    diag = float(np.linalg.norm(hi - lo))
    key, ids = {}, []
    for v in np.round(tri.reshape(-1, 3) / 0.25).astype(int):
        ids.append(key.setdefault(tuple(v), len(key)))
    P = np.array(list(key)) * 0.25
    F = np.array(ids).reshape(-1, 3)
    N = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
    A = np.linalg.norm(N, axis=1)
    F, N = F[A > 1e-3], N[A > 1e-3] / A[A > 1e-3][:, None]
    side = {}
    for i, f in enumerate(F):
        for a, b in ((f[0], f[1]), (f[1], f[2]), (f[2], f[0])):
            side.setdefault((min(a, b), max(a, b)), []).append(i)
    sharp = {}
    for (a, b), fs in side.items():
        ns = N[fs]
        if len(fs) == 1 or float((ns @ ns.T).min()) < SHARP:
            o = ns.sum(0)
            m = np.linalg.norm(o)
            sharp[(a, b)] = o / m if m > 1e-3 else ns[0]
    # straight runs joined
    at = {}
    for e in sharp:
        at.setdefault(e[0], []).append(e)
        at.setdefault(e[1], []).append(e)
    done, runs = set(), []
    for e in sorted(sharp, key=lambda e: -np.linalg.norm(P[e[1]] - P[e[0]])):
        if e in done:
            continue
        done.add(e)
        d = P[e[1]] - P[e[0]]
        d /= np.linalg.norm(d) or 1.0
        ends = [e[0], e[1]]
        for k, way in ((1, d), (0, -d)):
            while True:
                best = None
                for n in at[ends[k]]:
                    if n in done:
                        continue
                    o = n[0] if n[1] == ends[k] else n[1]
                    s = P[o] - P[ends[k]]
                    if s @ way > 0.996 * (np.linalg.norm(s) or 1.0):
                        best = (n, o)
                if not best:
                    break
                done.add(best[0])
                ends[k] = best[1]
        runs.append((P[ends[0]], P[ends[1]], sharp[e]))
    least, seen, out = max(6.0, 0.06 * diag), set(), []
    for a, b, o in sorted(runs, key=lambda r: -np.linalg.norm(r[1] - r[0])):
        if np.linalg.norm(b - a) < least or len(out) >= MAX_EDGES:
            break
        k = tuple(sorted((tuple(np.round(a / 5.0).astype(int)), tuple(np.round(b / 5.0).astype(int)))))
        if k not in seen:
            seen.add(k)
            out.append((a, b, o))
    box = 4.0 * float((hi - lo).sum())
    if sum(np.linalg.norm(b - a) for a, b, _ in out) < 0.6 * box:
        out += frame(lo, hi)
    return out, diag, frame(lo, hi)


def frame(lo, hi):
    out, c = [], (lo + hi) / 2
    for ax in range(3):
        u, v = [k for k in range(3) if k != ax]
        ends = lambda k: (lo, hi) if hi[k] - lo[k] > 6.0 else (lo,)  # a flat side: one line for two that would touch
        if hi[ax] - lo[ax] <= 6.0:
            continue
        for su in ends(u):
            for sv in ends(v):
                a = lo.copy()
                a[u], a[v] = su[u], sv[v]
                b = a.copy()
                b[ax] = hi[ax]
                o = (a + b) / 2 - c
                out.append((a, b, o / (np.linalg.norm(o) or 1.0)))
    return out


def coat(template, texture):
    """the border's own see-through strips, in this texture: file, node, strips (their lines are still the border's)"""
    from pyffi.formats.nif import NifFormat
    d = NifFormat.Data()
    d.read(io.BytesIO(template))
    root = d.roots[0]
    strips = next(b for b in root.tree() if isinstance(b, NifFormat.NiTriStrips) and
                  any(isinstance(p, NifFormat.NiAlphaProperty) for p in b.get_properties()) and
                  any(isinstance(p, NifFormat.NiTexturingProperty) for p in b.get_properties()))
    node = next(c for c in root.children if c is not None and strips in (c.children or []))
    for p in strips.get_properties():
        if isinstance(p, NifFormat.NiTexturingProperty):
            p.controller = None
            p.base_texture.source.file_name = ("textures\\" + texture).encode()
        if isinstance(p, NifFormat.BSShaderNoLightingProperty):
            p.file_name = ("textures\\" + texture).encode()
            p.falloff_start_angle = p.falloff_stop_angle = p.falloff_start_opacity = p.falloff_stop_opacity = 1.0
        if isinstance(p, NifFormat.NiMaterialProperty):
            p.emissive_color.r = p.emissive_color.g = p.emissive_color.b = 1.0
            p.alpha = 1.0
        if isinstance(p, NifFormat.NiAlphaProperty):
            p.flags = 4333  # blend, source alpha, one minus source alpha: seen against a bright sky and wall too
    st = NifFormat.NiStencilProperty()
    st.flags, st.stencil_ref, st.stencil_mask = 19840, 0, 0xFFFFFFFF  # both sides
    strips.num_properties += 1
    strips.properties.update_size()
    strips.properties[strips.num_properties - 1] = st
    return d, root, strips, node


def shell(tri):
    """the shape itself, a little off its surface: points, their normals, triangles, seen from both sides (a plant's leaves) or
    not. None: too many points for one mesh"""
    lo, hi = tri.reshape(-1, 3).min(0), tri.reshape(-1, 3).max(0)
    off = min(0.8, max(0.3, 0.003 * float(np.linalg.norm(hi - lo))))
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    area = np.linalg.norm(n, axis=1)
    tri, n, area = tri[area > 1e-3], n[area > 1e-3], area[area > 1e-3]
    if not len(tri):
        return None
    unit = n / area[:, None]
    _, at = np.unique(np.round(tri.reshape(-1, 3) / 0.1).astype(np.int64), axis=0, return_inverse=True)
    at = at.reshape(-1)
    # points at one place are one, but where faces look away from each other (a leaf's two sides): one for each side
    group, points, F = {}, [], np.zeros(len(at), int)
    order = np.argsort(-np.repeat(area, 3), kind="stable")
    P = tri.reshape(-1, 3)
    for k in order:
        f = unit[k // 3]
        for g in group.setdefault(int(at[k]), []):
            if float(points[g][2] @ f) > -0.35:
                points[g][1] += n[k // 3]
                break
        else:
            g = len(points)
            points.append([P[k], n[k // 3].copy(), f])
            group[int(at[k])].append(g)
        F[k] = g
    if len(points) > 65535 or len(tri) > 65535:
        return None
    N = np.array([p[1] for p in points])
    size = np.linalg.norm(N, axis=1)
    N = np.where(size[:, None] > 1e-6, N / np.maximum(size, 1e-6)[:, None], np.array([p[2] for p in points]))
    V = np.array([p[0] for p in points]) + N * off
    F = F.reshape(-1, 3)
    F = F[(F[:, 0] != F[:, 1]) & (F[:, 1] != F[:, 2]) & (F[:, 0] != F[:, 2])]
    sides = {}
    for a, b, c in F:
        for e in ((a, b), (b, c), (c, a)):
            sides[min(e), max(e)] = sides.get((min(e), max(e)), 0) + 1
    return V, N, F, sum(1 for v in sides.values() if v == 1) > 0.25 * len(sides)


def shell_mesh(template, made, out, scrap=False):
    """the highlight, green, with its red twin and (scrap) its yellow one hidden, as mesh() has them"""
    from pyffi.formats.nif import NifFormat
    V, N, F, both = made
    d, root, strips, node = coat(template, SHELL)
    data = NifFormat.NiTriShapeData()
    data.num_vertices = len(V)
    data.has_vertices = data.has_normals = data.has_vertex_colors = data.has_uv = True
    data.num_uv_sets = 1
    if hasattr(data, "bs_num_uv_sets"):
        data.bs_num_uv_sets = 1
    data.consistency_flags = strips.data.consistency_flags
    for f in (data.vertices, data.normals, data.vertex_colors, data.uv_sets):
        f.update_size()
    for i in range(len(V)):
        v, m, c, t = data.vertices[i], data.normals[i], data.vertex_colors[i], data.uv_sets[0][i]
        v.x, v.y, v.z = map(float, V[i])
        m.x, m.y, m.z = map(float, N[i])
        c.r = c.g = c.b = c.a = 1.0
        t.u = t.v = 0.5
    data.set_triangles([tuple(int(x) for x in f) for f in F])
    data.update_center_radius()
    shapes = []
    for name, tex in [(b"Good", TEXTURE), (b"Bad", BAD)] + ([(b"Scrap", SCRAP)] if scrap else []):
        s = coat(template, SHELLS[tex])[2]
        t = NifFormat.NiTriShape()
        t.name, t.flags = name, s.flags | (1 if shapes else 0)
        t.rotation.set_identity()
        t.scale = 1.0
        t.data = data
        ps = [p for p in s.get_properties() if both or not isinstance(p, NifFormat.NiStencilProperty)]
        t.num_properties = len(ps)
        t.properties.update_size()
        for i, p in enumerate(ps):
            t.properties[i] = p
            if isinstance(p, NifFormat.BSShaderNoLightingProperty):
                p.falloff_start_angle, p.falloff_stop_angle, p.falloff_start_opacity, p.falloff_stop_opacity = RIM
        shapes.append(t)
    node.collision_object = None
    node.num_children = len(shapes)
    node.children.update_size()
    for i, t in enumerate(shapes):
        node.children[i] = t
    alone(root, node)
    save(d, out)


def alone(root, *nodes):
    """these nodes under a mesh's root, nothing else, and nothing the game would move or collide with"""
    from pyffi.formats.nif import NifFormat
    root.num_children = len(nodes)
    root.children.update_size()
    for i, n in enumerate(nodes):
        root.children[i] = n
    for x in root.extra_data_list:
        if isinstance(x, NifFormat.BSXFlags):
            x.integer_data = 0


def save(d, out):
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "wb") as f:
        d.write(f)


def copy_mesh(template, sources, out):
    """the piece itself, see-through: its own shapes and textures, blended at GHOST_ALPHA; no collision, bones or movement"""
    from pyffi.formats.nif import NifFormat as N
    d, root, _, _ = coat(template, SHELL)
    faint = {}

    def see_through(shape):
        have = [p for p in shape.get_properties() if p is not None and not isinstance(p, (N.NiAlphaProperty, N.NiMaterialProperty))]
        old = {type(p): p for p in shape.get_properties() if p is not None}
        m, a = old.get(N.NiMaterialProperty), old.get(N.NiAlphaProperty)
        if id(m) not in faint:
            f = N.NiMaterialProperty()
            if m is not None:
                for c in ("ambient_color", "diffuse_color", "specular_color", "emissive_color"):
                    for x in "rgb":
                        setattr(getattr(f, c), x, getattr(getattr(m, c), x))
                f.glossiness, f.name = m.glossiness, m.name
                if hasattr(m, "emit_multi"):
                    f.emit_multi = m.emit_multi
            else:
                f.specular_color.r = f.specular_color.g = f.specular_color.b = 1.0
                f.glossiness = 10.0
            f.alpha = GHOST_ALPHA * (m.alpha if m is not None else 1.0)
            faint[id(m)] = f
        b = N.NiAlphaProperty()
        b.flags = 4333  # blend, source alpha, one minus source alpha
        if a is not None and a.flags & 0x200:  # cut out by its texture's alpha (leaves, wire): still, at the copy's strength
            b.flags |= 0x200
            b.threshold = int(a.threshold * GHOST_ALPHA)
        ps = have + [faint[id(m)], b]
        shape.num_properties = len(ps)
        shape.properties.update_size()
        for i, p in enumerate(ps):
            shape.properties[i] = p
            p.controller = None
            if hasattr(getattr(p, "shader_flags", None), "sf_skinned"):  # drawn by bones it has no more: a pane over half the screen (the turret)
                p.shader_flags.sf_skinned = 0
        shape.skin_instance = None

    def strip(b):
        """a node with only what is drawn left in it; None: nothing"""
        if b is None or b.name in (b"EditorMarker",) or getattr(b, "flags", 0) & 1:
            return None
        if isinstance(b, N.NiTriBasedGeom):
            if not b.data or not b.data.num_vertices:
                return None
            see_through(b)
        elif not isinstance(b, N.NiNode):  # lights, sparks
            return None
        b.collision_object = None
        b.controller = None
        b.num_extra_data_list = 0
        b.extra_data_list.update_size()
        if isinstance(b, N.NiNode):
            kids = [k for k in (strip(c) for c in b.children) if k is not None]
            if not kids:
                return None
            b.num_children = len(kids)
            b.children.update_size()
            for i, k in enumerate(kids):
                b.children[i] = k
            b.num_effects = 0
            b.effects.update_size()
        return b
    nodes = []
    for s in sources:
        q = N.Data()
        q.read(io.BytesIO(s))
        top = strip(q.roots[0])
        if top is None:
            continue
        n = N.NiNode()  # (triangles() leaves a root's own place out, as the game does)
        n.name, n.flags = b"Copy", 14
        n.rotation.set_identity()
        n.scale = 1.0
        kids = list(top.children) if isinstance(top, N.NiNode) else [top]
        n.num_children = len(kids)
        n.children.update_size()
        for i, k in enumerate(kids):
            n.children[i] = k
        nodes.append(n)
    if not nodes:
        raise ValueError("nothing is drawn")
    alone(root, *nodes)
    save(d, out)


def mesh(template, lines, diag, out, texture=TEXTURE, thin=1.0, bar=False, scrap=False):
    from pyffi.formats.nif import NifFormat
    d, root, strips, node = coat(template, texture)
    w = thin * min(1.1, max(0.35, 0.004 * diag))  # half a line's width
    V, S = [], []
    for a, b, o in lines:
        e = (b - a) / (np.linalg.norm(b - a) or 1.0)
        o = o - e * (o @ e)
        o = o / (np.linalg.norm(o) or 1.0)
        s = np.cross(e, o)
        if bar:
            w = 0.5
        else:
            a, b = a + o * (w + 0.4) - e * w, b + o * (w + 0.4) + e * w
        for x in (s, o):  # two bands, crossed: a line from every side
            n = len(V)
            V += [a - x * w, a + x * w, b - x * w, b + x * w]
            S += ([S[-1], n] if S else []) + [n, n + 1, n + 2, n + 3]
    data = strips.data
    data.num_uv_sets = 1
    if hasattr(data, "bs_num_uv_sets"):
        data.bs_num_uv_sets = 1
    data.num_vertices = len(V)
    for f in (data.vertices, data.normals, data.vertex_colors, data.uv_sets, data.tangents, data.bitangents):
        f.update_size()
    for i, v in enumerate(V):
        data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = v
        data.normals[i].x, data.normals[i].y, data.normals[i].z = 0.0, 0.0, 1.0
        c = data.vertex_colors[i]
        c.r = c.g = c.b = c.a = 1.0
        data.uv_sets[0][i].u = data.uv_sets[0][i].v = 0.5
    data.num_strips = 1
    data.strip_lengths.update_size()
    data.strip_lengths[0] = len(S)
    data.has_points = True
    data.points.update_size()
    for i, v in enumerate(S):
        data.points[0][i] = v
    data.num_triangles = len(S) - 2
    data.update_center_radius()
    if bar:
        data.radius = 1000.0  # stretched by its matrix, which the game's own bound doesn't follow
    node.collision_object = None
    node.num_children = 1
    node.children.update_size()
    node.children[0] = strips
    if texture == TEXTURE:  # the same lines in red, hidden: a carried piece where it can't go (ws_ghost.inc Paint)
        more = [(b"Bad", BAD)] + ([(b"Scrap", SCRAP)] if scrap else [])
        node.num_children = 1 + len(more)
        node.children.update_size()
        for k, (name, tex) in enumerate(more, 1):
            twin = coat(template, tex)[2]
            twin.name, twin.flags, twin.data = name, strips.flags | 1, strips.data
            node.children[k] = twin
    root.num_children = 1
    root.children.update_size()
    root.children[0] = node
    for x in root.extra_data_list:
        if isinstance(x, NifFormat.BSXFlags):
            x.integer_data = 0
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "wb") as f:
        d.write(f)
    V = np.array(V)
    return V.min(0), V.max(0)


def one(job):
    fid, edid, sources, template, out = job
    try:
        t = [triangles(s) for s in sources]
        t = np.concatenate([x for x in t if len(x)])
        own = out.name.startswith("v")
        made = shell(t)
        if made:
            shell_mesh(template, made, out, scrap=own)
        else:
            lines, diag, _ = edges(t)
            mesh(template, lines, diag, out, scrap=own)
        n = len(made[2]) if made else 0
        if own:  # one of New Vegas's own: the highlight alone, nothing is ever left of it
            return fid, edid, n, None, ""
        copy_mesh(template, sources, out.with_name(out.stem + "_f.nif"))
        lo, hi = t.reshape(-1, 3).min(0), t.reshape(-1, 3).max(0)
        return fid, edid, n, [int(v) for v in np.concatenate((np.floor(lo), np.ceil(hi)))], ""
    except Exception as e:
        return fid, edid, 0, None, "%s: %s" % (type(e).__name__, e)


def models(esm, wanted):
    """form id -> model path, of these records of an esm (main file ids)"""
    out, at = {}, 24 + struct.unpack_from("<I", esm, 4)[0]
    while at < len(esm):
        n = struct.unpack_from("<I", esm, at + 4)[0]
        label = esm[at + 8:at + 12]
        if label in (b"CELL", b"WRLD", b"DIAL"):  # (groups in groups, and nothing with a model)
            at += n
            continue
        o, end = at + 24, at + n
        while o < end:
            size, flags, fid = struct.unpack_from("<III", esm, o + 4)
            if fid in wanted and not flags & 0x40000:
                for k, v in esp.subrecords(esm[o + 24:o + 24 + size]):
                    if k == "MODL":
                        out[fid] = v.rstrip(b"\0").decode("latin1")
                        break
            o += 24 + size
        at = end
    return out


def ghost_id(low):
    return 0xE000 | (low & 0xFFF)


def main():
    data = Path(sys.argv[1])
    arg = lambda n, v: sys.argv[sys.argv.index(n) + 1] if n in sys.argv else v
    only = set(filter(None, arg("--only", "").lower().split(",")))
    import dds
    meshes = nv_own.Data(data)
    template = meshes.read(TEMPLATE)
    for name, (r, g, b, alpha) in COLOURS.items():
        tex = data.joinpath("textures", *name.split("\\"))
        a = np.zeros((16, 16, 4), np.uint8)
        a[:] = (r, g, b, int(alpha * 255))
        tex.parent.mkdir(parents=True, exist_ok=True)
        dds.save(a, str(tex), "DXT5")
    p = data / "NVWorkshop.esp"
    jobs, missing, used = [], [], {}

    def source(model):
        try:
            return meshes.read("meshes\\" + model.lower())
        except Exception:
            return None
    recs = [(struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF, t, r) for t, r in read_plugin(p.read_bytes())]
    for low, t, r in recs:
        if not 0x800 <= low < 0xE000 or t in ("SOUN", "REFR", "CELL", "SCPT", "GMST"):
            continue
        subs = esp.subrecords(r[24:]) if not struct.unpack_from("<I", r, 8)[0] & 0x40000 else []
        s = {}
        for k, v in subs:
            s.setdefault(k, v)
        edid = s.get("EDID", b"").rstrip(b"\0").decode("latin1")
        if "MODL" not in s or (only and edid.lower() not in only):
            continue
        model = s["MODL"].rstrip(b"\0").decode("latin1")
        names = [model]
        if t == "CREA":  # a turret: its body's meshes beside the skeleton
            names = [model.rsplit("\\", 1)[0] + "\\" + n.decode("latin1") for n in s.get("NIFZ", b"").split(b"\0") if n]
        src = [x for x in (source(n) for n in names) if x]
        g = ghost_id(low)
        if g in used:
            sys.exit("ghost_esp: %06X and %06X would share %06X" % (used[g], low, g))
        used[g] = low
        if src:
            jobs.append((low, edid, src, template, data / "meshes" / "nvws" / "ghost" / ("%06x.nif" % low)))
        else:
            missing.append((low, edid, names))
    # what the player can scrap of New Vegas's own (clutter.txt): lit by the same lines under the crosshair
    junk = {}
    for line in (data / "NVWorkshop" / "clutter.txt").read_text(errors="replace").splitlines():
        w = line.split()
        if len(w) >= 6 and re.fullmatch("[0-9A-Fa-f]{8}", w[0]) and re.fullmatch("00[0-9A-Fa-f]{6}", w[1]):
            junk[int(w[1], 16)] = w[2]
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    for fid, model in sorted(models(esm, junk).items()) if not only else ():
        src = source(model) if model.lower().endswith(".nif") else None  # (a tree's .spt: lit by a light)
        if src:
            jobs.append((fid, "junk %s %s" % (junk[fid], model), [src], template, data / "meshes" / "nvws" / "ghost" / ("v%06x.nif" % fid)))
    x = np.array([0.5, 0.0, 0.0])  # (also a car mod's wrecks, boxed in bars: the world's scrap; and a wire in hand)
    mesh(template, [(-x, x, np.array([0.0, 0.0, 1.0]))], 1.0, data / "meshes" / "nvws" / "ghost" / "bar.nif", bar=True, scrap=True)
    with crew.pool(int(arg("--jobs", "4"))) as pool:
        done = pool.map(one, jobs, chunksize=4)
    bad = [d for d in done if d[4]]
    n = sorted(d[2] for d in done if not d[4])
    size = sum(f.stat().st_size for f in (data / "meshes" / "nvws" / "ghost").glob("*.nif"))
    print("ghost_esp: %d highlights (triangles: median %d, most %d; %d of lines), %.1f MB, %d without a mesh, %d failed" % (
        len(n), n[len(n) // 2] if n else 0, n[-1] if n else 0, n.count(0), size / 1e6, len(missing), len(bad)))
    for x in missing[:10] + bad[:10]:
        print("  ", x)
    if not any(d[3] for d in done) and not only:
        sys.exit("ghost_esp: nothing was made; %s is left as it was" % p)
    if not only:
        h, d = esp.find_record(esm, "STAT", STAT_SRC)
        mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
        new = [("STAT", esp.clone("STAT", h, d, (mod_index << 24) | ghost_id(low), "NVWSGhost%04X" % low, set_subs={
            "MODL": esp.zstr("nvws\\ghost\\%06x_f.nif" % low), "OBND": struct.pack("<6h", *b)}))
            for low, _, _, b, err in done if b and not err]
        kept = [(t, r) for low, t, r in recs if not RANGE[0] <= low < RANGE[1]]
        p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
        print("ghost_esp: %s: %d records kept, %d added" % (p, len(kept), len(new)))
    if bad or missing:
        sys.exit(1)


if __name__ == "__main__":
    main()
