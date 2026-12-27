#!/usr/bin/env python3
"""lever_nif.py DATA F4DATA: a switch's lever as a part of its own, and how it moves (DATA/NVWorkshop/levers.txt).

Fallout 4's three hand switches (powerfile.SWITCHES that aren't generators) hold their moving parts on nodes of their own
(b_Switch or b_Lever, and b_Label, the small sign behind the handle), and their sequences TurningOff and TurningOn turn
and slide them: 0.83 s, the lever's 1 s. Ours were one still shape (the review, 25 Dec: "its lever doesn't move").
This runs last, on the finished mesh: the triangles Fallout 4 puts on a moving node are cut out of ours by their
corners' places, into a shape named after the node, in the node's own space, standing as the switch does when on.
ws_levers.inc turns and moves it. A second run changes nothing. The collision stays as it was made.

levers.txt (made from the player's Fallout 4, never in git), a line for each part and way:
  <piece, 6 hex> <node> on|off <seconds> <samples>  then for each sample: angle about x, x, y, z
"""
import sys
import tempfile
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
SAMPLES = 25
PARTS = ("b_Switch", "b_Lever", "b_Label")
WAYS = {"TurningOff": "off", "TurningOn": "on"}


def at(group, t, usual):
    """a key group (door_nif._keygroup) at time t: linear, or quadratic (Gamebryo's: Hermite with the keys' tangents;
    the file's first one, nifgen's "forward", is the way in, the second the way out: the switch's key at 0.63 s, held after
    it, has -1.58 and 0)"""
    if group is None:
        return np.asarray(usual, float)
    kind, ks = group
    if t <= ks[0][0]:
        return np.asarray(ks[0][1], float)
    for a, b in zip(ks, ks[1:]):
        if t <= b[0] and b[0] > a[0]:
            u = (t - a[0]) / (b[0] - a[0])
            p, q = np.asarray(a[1], float), np.asarray(b[1], float)
            if kind != 2:
                return p + (q - p) * u
            m, n = np.asarray(a[3], float), np.asarray(b[2], float)  # out of a, into b
            return (2*u**3 - 3*u**2 + 1) * p + (3*u**2 - 2*u**3) * q + (u**3 - 2*u**2 + u) * m + (u**3 - u**2) * n
    return np.asarray(ks[-1][1], float)


def moves(nif, nodes):
    """{node: {"on"|"off": (seconds, [[rx, x, y, z]] * SAMPLES)}}"""
    import door_nif
    out = {}
    for b in nif.blocks:
        way = WAYS.get(str(b.name)) if type(b).__name__ == "NiControllerSequence" else None
        for cb in b.controlled_blocks if way else ():
            n, it = str(cb.node_name), cb.interpolator
            if n not in PARTS or type(it).__name__ != "NiTransformInterpolator" or it.data is None:
                continue
            r = tr = None
            half = 0.0
            if str(it.data.rotation_type).endswith("XYZ_ROTATION_KEY"):
                g = [door_nif._keygroup(x) for x in it.data.xyz_rotations]
                yz = [sorted({round(abs(k[1]), 3) for k in x[1]}) if x else [0.0] for x in g[1:]]
                if yz not in ([[0.0], [0.0]], [[3.142], [3.142]]):
                    raise ValueError("%s turns about more than x: %s" % (n, yz))
                r, half = g[0], yz[0][0] and np.pi  # (half a turn about y and about z, the lever's, is half a turn about x)
            elif it.data.num_rotation_keys:
                raise ValueError("%s has quaternion keys" % n)
            if it.data.translations.num_keys:
                tr = door_nif._keygroup(it.data.translations)
            end = float(b.stop_time)
            out.setdefault(n, {})[way] = (end, [[float(at(r, t, 0.0)) + half, *at(tr, t, nodes[n].t)] for t in np.linspace(0, end, SAMPLES)])
    return out


def split(mesh, corners, pose):
    """cuts the triangles whose corners are corners[node] out of the mesh's shapes into one shape a node; pose: {node:
    (angle, place)} it stands in. Returns {node: triangles cut}"""
    import fnvnif
    d = fnvnif.load(str(mesh))
    root = d.roots[0]
    shapes = [s for s in root.children if type(s).__name__ == "NiTriShape"]
    names = {bytes(s.name).decode() for s in shapes}
    out = {}
    for node, (tris, back) in corners.items():
        if "lever " + node in names:
            continue
        want = {tuple(sorted(map(tuple, np.round(t * 10).astype(int)))) for t in tris}
        near = lambda t: tuple(sorted(map(tuple, np.round(t * 10).astype(int)))) in want  # noqa: E731
        for s in list(shapes):
            V = np.array([(v.x, v.y, v.z) for v in s.data.vertices])
            T = np.array([(t.v_1, t.v_2, t.v_3) for t in s.data.triangles])
            mine = np.array([near(V[t]) for t in T], bool)
            if not mine.any():
                continue
            N = np.array([(v.x, v.y, v.z) for v in s.data.normals])
            UV = np.array([(u.u, u.v) for u in s.data.uv_sets[0]])
            keep = np.unique(T[mine])
            to = np.zeros(len(V), int)
            to[keep] = np.arange(len(keep))
            R, t0 = back
            part = fnvnif._tri_shape({"name": "lever " + node, "V": (V[keep] - t0) @ R, "N": N[keep] @ R, "UV": UV[keep],
                                      "tris": to[T[mine]]}, s)
            if s.data.has_vertex_colors:  # (without them the game doesn't draw it: the shape's look reads them)
                part.data.has_vertex_colors = True
                part.data.vertex_colors.update_size()
                for x, i in zip(part.data.vertex_colors, keep):
                    c = s.data.vertex_colors[int(i)]
                    x.r, x.g, x.b, x.a = c.r, c.g, c.b, c.a
            # properties of its own (from the file, read once more): the game keeps what it draws with a shape's shader
            # property, and of shapes that shared one only the first was drawn
            again = next(x for x in fnvnif.load(str(mesh)).roots[0].children if x is not None and bytes(x.name) == bytes(s.name))
            for p in list(again.properties):
                part.add_property(p)
            root.add_child(part)
            part.update_tangent_space(as_extra=False)
            a, place = pose[node]
            c, si = np.cos(a), np.sin(a)
            m = part.rotation  # NIF rotations are stored transposed (door_nif.build)
            m.m_11, m.m_12, m.m_13, m.m_21, m.m_22, m.m_23, m.m_31, m.m_32, m.m_33 = 1, 0, 0, 0, c, si, 0, -si, c
            part.translation.x, part.translation.y, part.translation.z = (float(x) for x in place)
            rest = T[~mine]
            s.data.num_triangles, s.data.num_triangle_points = len(rest), 3 * len(rest)
            s.data.triangles.update_size()
            for x, t in zip(s.data.triangles, rest):
                x.v_1, x.v_2, x.v_3 = (int(v) for v in t)
            if not len(rest):  # (the pylon switch's second shape is nothing but the switch)
                root.remove_child(s)
                shapes.remove(s)
            out[node] = out.get(node, 0) + int(mine.sum())
    if out:
        fnvnif.write(d, mesh)
    return out


def main():
    data, f4data = Path(sys.argv[1]), sys.argv[2]
    import door_nif
    import f4nif
    from nifgen.formats.nif import NifFile
    from powerfile import SWITCHES
    from nv_own import F4Data
    f4, lines = F4Data(f4data), []
    rows = [l.split("\t") for l in (data / "NVWorkshop" / "pieces.tsv").read_text().splitlines()]
    for r in rows:
        if len(r) < 5 or r[2] not in SWITCHES or "Generator" in r[2]:
            continue
        mesh = data / "meshes" / "nvws" / (r[1].lower() + ".nif")
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / "src.nif"
            src.write_bytes(f4.read("meshes\\" + r[4]))
            shapes, nodes = f4nif.read(src)
            mv = moves(NifFile.from_path(str(src)), nodes)
        corners = {}
        for sh in shapes:
            if sh.tris is None or not len(sh.tris):
                continue
            tn = door_nif.tri_nodes(sh, set(mv))
            for n in mv:
                if (tn == n).any():
                    corners.setdefault(n, []).append(sh.V[np.asarray(sh.tris)[tn == n]])
        corners = {n: (np.concatenate(c), (nodes[n].R, nodes[n].t)) for n, c in corners.items()}
        cut = split(mesh, corners, {n: (mv[n]["off"][1][0][0], mv[n]["off"][1][0][1:]) for n in corners})
        want = {n: len(c[0]) for n, c in corners.items()}
        if cut and cut != want:
            raise SystemExit("levers: %s: cut %s, Fallout 4's has %s" % (r[1], cut, want))
        print("levers: %s: %s" % (r[1], ", ".join("%s %d triangles" % x for x in cut.items()) or "cut before"))
        for n in corners:
            for way, (sec, s) in sorted(mv[n].items()):
                lines.append("%s %s %s %.4f %d  %s" % (r[0], n, way, sec, len(s), " ".join("%.4f" % v for x in s for v in x)))
    if len(lines) != 10:  # the three switches: two parts each on two of them, one on the lever, both ways
        raise SystemExit("levers: %d lines, not 10" % len(lines))
    (data / "NVWorkshop" / "levers.txt").write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
