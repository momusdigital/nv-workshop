#!/usr/bin/env python3
"""spike2_convert.py GAME_DATA: phase 0 spike 2. Converts three of Fallout 4's shack pieces (a wall, a floor, a
stair) into New Vegas statics with rebuilt box collision, and writes NVWorkshopTest.esp with a STAT for each.

Runs with the shared converter's Python (f4conv/run.sh's venv and PYTHONPATH). Reads the
creator's own Fallout 4 ($F4DATA, default ~/f4pa/game/Data) and New Vegas (GAME_DATA: the lab copy's Data folder);
writes into GAME_DATA only (meshes\\nvws, textures\\nvws, NVWorkshopTest.esp). Nothing it writes goes in git.

Collision: F4's own (bhkPhysicsSystem, Havok 2014) is not read. Each piece gets boxes in model space on a New Vegas
template's fixed rigid body (the power armor station's method, fnvnif.boxes_collision), on layer 2 (ANIMSTATIC), the
layer the navmesh obstacle manager takes (spike 1). A wall and a floor are one box each (their mesh bounds). A stair
is sliced along its run: one box per slice, as high as the mesh's top in that slice.
"""
import os
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "f4conv"))
import bgsm  # noqa: E402
import nv_own  # noqa: E402
import dds  # noqa: E402
import esp  # noqa: E402
import f4nif  # noqa: E402
import fnvnif  # noqa: E402
from pyffi.formats.nif import NifFormat  # noqa: E402

TEMPLATE = r"meshes\clutter\reloadingbench\reloadingbench.nif"  # a fixed rigid body with one convex shape
# key -> (F4 mesh, kind, form ID low bits, EDID)
PIECES = {
    "wall": (r"Meshes\Architecture\Shacks\ShackWallFlat03.nif", "box", 0x800, "NVWSShackWallFlat03"),
    "floor": (r"Meshes\Architecture\Shacks\ShackMidFloor01.nif", "box", 0x801, "NVWSShackMidFloor01"),
    "stair": (r"Meshes\Architecture\Shacks\ShackBalconyStairs01.nif", "stair", 0x802, "NVWSShackBalconyStairs01"),
}
STAT_SRC = 0x0005F342  # JerseyBarricade01: the STAT cloned for each piece (model and bounds replaced)
ANIMSTATIC = 2


def textures(f4, shape, outdir, rel, cache):
    mat = None
    if shape.material.lower().endswith(".bgsm"):
        mat = bgsm.read(f4.read("Materials\\" + shape.material.replace("/", "\\").split("aterials\\", 1)[-1]))
    t = mat["textures"] if mat else {}

    def tex(key, i):
        p = t.get(key) or (shape.textures[i] if len(shape.textures) > i else "")
        if not p:
            return None
        p = p.replace("/", "\\")
        return p if p.lower().startswith("textures\\") else "Textures\\" + p

    d_path, n_path = tex("diffuse", 0), tex("normal", 1)
    if (d_path, n_path) in cache:
        return cache[(d_path, n_path)]
    base = Path(d_path.replace("\\", "/")).stem.lower().removesuffix("_d")
    outdir.mkdir(parents=True, exist_ok=True)
    diffuse = dds.load(f4.read(d_path))
    alpha = bool((diffuse[:, :, 3] < 250).any())
    dds.save(diffuse, outdir / ("%s_d.dds" % base), "DXT5" if alpha else "DXT1")
    dds.save(dds.fnv_normal(dds.load(f4.read(n_path))), outdir / ("%s_n.dds" % base), "DXT5")
    res = (["textures\\%s\\%s_d.dds" % (rel, base), "textures\\%s\\%s_n.dds" % (rel, base)], alpha)
    cache[(d_path, n_path)] = res
    print("  textures %s -> %s_d/_n (alpha %s)" % (d_path, base, alpha))
    return res


def stair_boxes(V, step=16.0, ax=None):
    """Boxes along the stair's run (ax, else its longest horizontal axis): each slice as high as the mesh's top there."""
    lo, hi = V.min(0), V.max(0)
    if ax is None:
        ax = 0 if (hi[0] - lo[0]) >= (hi[1] - lo[1]) else 1
    other = 1 - ax
    boxes = []
    a = lo[ax]
    while a < hi[ax] - 1e-3:
        b = min(a + step, hi[ax])
        m = (V[:, ax] >= a - 1e-3) & (V[:, ax] <= b + 1e-3)
        top = float(V[m, 2].max()) if m.any() else None
        box = [0.0] * 6
        box[ax], box[3 + ax] = a, b
        box[other], box[3 + other] = lo[other], hi[other]
        box[2], box[5] = lo[2], top
        boxes.append(box)
        a = b
    # a slice with no vertex in it lies inside one long plank (the landing's boards have vertices only at their ends):
    # it takes the lower of the nearest tops on either side, not the floor (9 Dec: those slices were dropped, and a
    # settler on the landing fell through the hole)
    tops = [bx[5] for bx in boxes]
    for i, bx in enumerate(boxes):
        if tops[i] is None:
            left = next((tops[j] for j in range(i - 1, -1, -1) if tops[j] is not None), None)
            right = next((tops[j] for j in range(i + 1, len(tops)) if tops[j] is not None), None)
            sides = [t for t in (left, right) if t is not None]
            bx[5] = min(sides) if sides else lo[2]
        bx[5] = max(bx[5], lo[2] + 1.0)
    return [tuple(bx) for bx in boxes]


def stair_hulls(V, step=16.0, ax=None):
    """A stair as one convex ramp over its rising run plus boxes for the rest (landing, posts): the stepped boxes
    (stair_boxes) held the player at the first 19-unit step, then let them through from inside (9 Dec). Bethesda's
    own stairs collide as ramps. ax: the run's axis (convert_all.stair_layout reads it from the treads; else the longest
    horizontal one). Returns point lists, each a convex hull (model space)."""
    lo, hi = V.min(0), V.max(0)
    if ax is None:
        ax = 0 if (hi[0] - lo[0]) >= (hi[1] - lo[1]) else 1
    boxes = stair_boxes(V, step, ax)
    other = 1 - ax
    tops = [b[5] for b in boxes]
    i_top = int(np.argmax(tops))
    # walk away from the top towards the bottom while the tops keep falling: that is the rising run
    j = i_top
    dirn = 1 if i_top + 1 < len(boxes) and tops[i_top + 1] < tops[i_top] - 4 else -1
    while 0 <= j + dirn < len(boxes) and tops[j + dirn] < tops[j] - 4:
        j += dirn
    if j == i_top:  # no slice falls from the top one (Shack Steps 01: its top is a platform two slices deep)
        raise ValueError("no rising run from the top slice")
    run = sorted((i_top, j))
    a_top = boxes[i_top][ax + (3 if dirn > 0 else 0)]  # the top step's edge facing the run
    a_bot = boxes[j][ax + (3 if dirn > 0 else 0)]      # the bottom step's outer edge
    z_bot, z_top = float(lo[2]), float(tops[i_top])
    # New Vegas's player controller climbs a 45-degree ramp and not a 48-degree one (measured 9 Dec: 35, 40 and 45
    # climb to the landing, 48 holds the player at the foot and then lets them through). The base reaches out until the
    # ramp is 45 degrees at most (F4's balcony stair: 22 units in front of its first step).
    extra = max(0.0, (z_top - z_bot) - abs(a_top - a_bot))
    a_bot += float(os.environ.get("RAMP_EXTRA", extra)) * (1 if dirn > 0 else -1)
    pts = []
    for y in (lo[other], hi[other]):
        for a, z in ((a_bot, z_bot), (a_top, z_bot), (a_top, z_top)):
            p = [0.0, 0.0, 0.0]
            p[ax], p[other], p[2] = a, y, z
            pts.append(p)
    hulls = [np.array(pts)]
    for k, b in enumerate(boxes):
        # the top step stays as a box: the ramp ends at its near edge, and without it the landing had a hole one step
        # wide (9 Dec: a settler on the landing dropped through it; rays from above hit the ground there)
        if (run[0] <= k <= run[1] and k != i_top) or b[5] <= lo[2] + 2:
            continue
        hulls.append(np.array([(x, y, z) for x in (b[0], b[3]) for y in (b[1], b[4]) for z in (b[2], b[5])]))
    print("  ramp %s %.0f..%.0f, z %.0f..%.0f; %d other boxes" % ("xy"[ax], a_bot, a_top, z_bot, z_top, len(hulls) - 1))
    return hulls


def hulls_collision(d, hulls):
    """fnvnif.boxes_collision for any convex pieces: the template's fixed rigid body gets a bhkListShape of
    bhkConvexVerticesShapes, planes from scipy's hull (outward normal n, w = -n.p, Havok units)."""
    from scipy.spatial import ConvexHull
    for b in d.roots[0].tree():
        if isinstance(b, NifFormat.bhkRigidBody) and isinstance(b.shape, NifFormat.bhkConvexVerticesShape):
            old = b.shape
            ls = NifFormat.bhkListShape()
            ls.material = old.material
            ls.num_sub_shapes = len(hulls)
            ls.sub_shapes.update_size()
            ls.num_unknown_ints = len(hulls)
            ls.unknown_ints.update_size()
            for i, P in enumerate(hulls):
                P = np.asarray(P, float) / fnvnif.HAVOK
                h = ConvexHull(P)
                eq = np.unique(np.round(h.equations, 6), axis=0)
                sh = NifFormat.bhkConvexVerticesShape()
                sh.material = old.material
                sh.radius = old.radius
                for k in range(6):
                    sh.unknown_6_floats[k] = old.unknown_6_floats[k]
                V = P[h.vertices]
                sh.num_vertices = len(V)
                sh.vertices.update_size()
                for v, c in zip(sh.vertices, V):
                    v.x, v.y, v.z, v.w = float(c[0]), float(c[1]), float(c[2]), 0.0
                sh.num_normals = len(eq)
                sh.normals.update_size()
                for v, e in zip(sh.normals, eq):
                    v.x, v.y, v.z, v.w = float(e[0]), float(e[1]), float(e[2]), float(e[3])
                ls.sub_shapes[i] = sh
            b.shape = ls
            return len(hulls)
    return 0


def set_layer(d, layer):
    n = 0
    for b in d.roots[0].tree():
        if isinstance(b, (NifFormat.bhkRigidBody, NifFormat.bhkRigidBodyT)):
            b.layer = b.layer_copy = layer
            n += 1
    return n


def main():
    data = Path(sys.argv[1])
    f4 = nv_own.F4Data(os.environ.get("F4DATA", str(Path.home() / "f4pa" / "game" / "Data")))
    nv = nv_own.Data(data)
    work = Path("/dev/shm/nvws_spike2")
    work.mkdir(parents=True, exist_ok=True)
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    src_h, src_d = esp.find_record(esm, "STAT", STAT_SRC)
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)  # in the file: the master count (FalloutNV.esm only)
    records = []
    for key, (mesh, kind, fid, edid) in PIECES.items():
        print(key, mesh)
        (work / "src.nif").write_bytes(f4.read(mesh))
        (work / "tpl.nif").write_bytes(nv.read(TEMPLATE))
        shapes, _n = f4nif.read(work / "src.nif")
        tpl = fnvnif.load(str(work / "tpl.nif"))
        fnvnif.drop_shapes(tpl, deep=True)
        cache, allv = {}, []
        for sh in shapes:
            if not len(sh.tris) or sh.name.startswith("EditorMarker") or not (sh.material or any(sh.textures)):
                continue  # editor-only markers (Fallout 4 never draws them in the game)
            texs, alpha = textures(f4, sh, data / "textures" / "nvws", "nvws", cache)
            fnvnif.add_part(tpl, {"name": sh.name, "V": sh.V, "N": sh.N, "UV": sh.UV, "tris": sh.tris,
                                  "weights": None, "textures": texs, "alpha": alpha})
            allv.append(sh.V)
            print("  shape %s: %d verts, %d tris" % (sh.name, len(sh.V), len(sh.tris)))
        V = np.vstack(allv)
        lo, hi = V.min(0), V.max(0)
        if kind == "box":
            n_col = fnvnif.boxes_collision(tpl, [tuple(lo) + tuple(hi)])
        else:
            n_col = hulls_collision(tpl, stair_hulls(V))
        print("  bounds", lo.round(1), hi.round(1), "convex pieces", n_col,
              "layer->2 on", set_layer(tpl, ANIMSTATIC), "bodies")
        rel = "nvws\\%s.nif" % edid.lower()
        out = data / "meshes" / rel.replace("\\", "/")
        out.parent.mkdir(parents=True, exist_ok=True)
        fnvnif.write(tpl, out)
        obnd = struct.pack("<6h", *[int(np.floor(c)) for c in lo] + [int(np.ceil(c)) for c in hi])
        records.append(("STAT", esp.clone("STAT", src_h, src_d, (mod_index << 24) | fid, edid,
                                          set_subs={"OBND": obnd, "MODL": esp.zstr(rel)})))
        print("  wrote", out, "STAT %08X %s" % ((mod_index << 24) | fid, edid))
    (data / "NVWorkshopTest.esp").write_bytes(esp.plugin(records, author="NV Workshop phase 0"))
    print("wrote", data / "NVWorkshopTest.esp")


if __name__ == "__main__":
    main()
