#!/usr/bin/env python3
"""nv_swap.py DATA VANILLA_DATA [--table NV_SWAPS.tsv] [--dry] [--no-copy]: points pieces at New Vegas's own meshes (step 3,
class A; 17 Dec). Runs after the converter and the esp tools (firstrun/build.py nvassets), on a Data folder whose
NVWorkshop.esp, NVWorkshop\\snap.txt, connect.txt and pieces.tsv the converter wrote. Idempotent.

For each row of the table (fid, our edid, vanilla mesh, note, and seldom a turn: degrees about z, when the vanilla mesh faces another
way than the piece it replaces):
  - by default the record points at a copy of the vanilla mesh in meshes\\nvws\\nv\\ whose collision is on layer 2 and
    fixed (write_copy: New Vegas's own furniture is layer 1, never a navmesh obstacle, and a few pieces are dynamic
    clutter); the textures stay vanilla paths, so texture packs apply, mesh replacers don't. --no-copy points the record
    at the vanilla mesh itself (mesh packs apply too; the piece is then no obstacle to settlers);
  - the record (STAT or FURN) gets the vanilla mesh (or its copy) as its model (MODL; its texture hashes MODT dropped) and the mesh's
    own bounds (OBND); a FURN also gets the marker flags (MNAM) of New Vegas's own FURN record that uses that mesh (the
    one with the most markers), so the seats and beds in the vanilla mesh's BSFurnitureMarker are the ones used;
  - snap.txt's @bounds line becomes the vanilla mesh's bounds (build mode's footprint and held height);
  - pieces.tsv's shapes, tris and size become the vanilla mesh's (the size budget), and its nvmesh column names it
    (icons.py draws that mesh);
  - P-WS-Rotation (F4's turning pivot, unused here) is dropped from snap.txt and connect.txt;
  - a piece with snap or power points beyond P-WS-Autoplace / P-WS-Origin / P-WS-Rotation is refused (its points belong to its own
    mesh): fences, lights and powered pieces need their points measured on the new mesh first.
The mesh is read from the game's own BSAs (nv_own.py) and copied with its collision made fixed (write_copy); its textures keep
New Vegas's paths, so texture packs apply. The converted mesh it replaces is deleted.
"""
import csv
import io
import struct
import sys
import zlib
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nv_own  # noqa: E402
import esp  # noqa: E402
from components_esp import read_plugin  # noqa: E402
from pyffi.formats.nif import NifFormat  # noqa: E402

FREE_POINTS = ("@bounds", "P-WS-Autoplace", "P-WS-Origin", "P-WS-Rotation")
DROP_POINTS = ("P-WS-Rotation",)  # F4's turning pivot, read by nothing here: dropped with the old mesh (as a point name
# two swapped pieces would share, it would read as a snap match)
TABLE = Path(__file__).resolve().parent.parent / "NV_SWAPS.tsv"


def vanilla(nv, mesh, turn=0):
    """a vanilla mesh, turned about z. The root's own rotation is the ref's in the game, so what hangs from it turns, and the
    collision by a body that has a rotation of its own (bhkRigidBodyT)"""
    nif = NifFormat.Data()
    nif.read(io.BytesIO(nv.read(mesh)))
    if not turn:
        return nif
    c, s = np.cos(np.radians(turn)), np.sin(np.radians(turn))
    for root in nif.roots:
        for b in root.children:
            m, t = b.rotation, b.translation   # (rows: a vector times the matrix)
            for i in "123":
                x, y = getattr(m, "m_%s1" % i), getattr(m, "m_%s2" % i)
                setattr(m, "m_%s1" % i, x * c - y * s)
                setattr(m, "m_%s2" % i, x * s + y * c)
            t.x, t.y = t.x * c - t.y * s, t.x * s + t.y * c
        body = root.collision_object.body if root.collision_object else None
        if body is not None:
            if isinstance(body, NifFormat.bhkRigidBodyT):
                raise ValueError("%s: its body is turned already" % mesh)
            new = NifFormat.bhkRigidBodyT().deepcopy(body)
            new.rotation.z, new.rotation.w = float(np.sin(np.radians(turn / 2))), float(np.cos(np.radians(turn / 2)))
            new.shape, root.collision_object.body = body.shape, new
    return nif


def mesh_info(nif):
    """(bounds lo, hi, shapes, triangles) of a mesh: every drawn shape with its node transforms, collision and
    editor markers left out"""
    pts, shapes, tris = [], 0, 0

    def xf(b):
        M = np.eye(4)
        r = b.rotation
        M[:3, :3] = np.array([[r.m_11, r.m_21, r.m_31], [r.m_12, r.m_22, r.m_32], [r.m_13, r.m_23, r.m_33]]) * b.scale
        M[:3, 3] = [b.translation.x, b.translation.y, b.translation.z]
        return M

    def walk(b, M):
        nonlocal shapes, tris
        if b is None or isinstance(b, NifFormat.RootCollisionNode):
            return
        name = b.name.decode("latin1", "replace").lower() if getattr(b, "name", None) else ""
        if "editormarker" in name:
            return
        M2 = M @ xf(b) if isinstance(b, NifFormat.NiAVObject) else M
        if isinstance(b, (NifFormat.NiTriShape, NifFormat.NiTriStrips)) and b.data and b.data.num_vertices:
            V = np.c_[np.array([[v.x, v.y, v.z] for v in b.data.vertices]), np.ones(b.data.num_vertices)] @ M2.T
            pts.append(V[:, :3])
            shapes += 1
            tris += len(b.data.get_triangles())
        for c in getattr(b, "children", []) or []:
            walk(c, M2)
    for r in nif.roots:
        walk(r, np.eye(4))
    P = np.vstack(pts)
    return P.min(0), P.max(0), shapes, tris


COPY_DIR = "meshes\\nvws\\nv"
ANIMSTATIC, FIXED_MOTION, FIXED_QUALITY = 2, 7, 1


def write_copy(nif, mesh, data):
    """The vanilla mesh copied to meshes\\nvws\\nv\\<name>.nif with every rigid body on layer 2 (ANIMSTATIC) and fixed
    (motion 7, quality 1), as the converter's pieces are; textures untouched (vanilla paths). 17 Dec: New Vegas's own
    furniture collision is layer 1 (STATIC), which the navmesh obstacle manager never takes (spike 1), and a few are
    dynamic clutter (the desk, cabinets, toolbox, crate: layer 2 motion 6, or 10/4); the layer lives in the model's
    shared collision, so it can't be set on our refs alone. Returns the copy's path (meshes\\...)."""
    for r in nif.roots:
        for b in r.tree():
            if isinstance(b, (NifFormat.bhkRigidBody, NifFormat.bhkRigidBodyT)):
                b.layer = b.layer_copy = ANIMSTATIC
                b.motion_system = FIXED_MOTION
                b.quality_type = FIXED_QUALITY
    rel = COPY_DIR + "\\" + mesh.rsplit("\\", 1)[-1]
    out = data / rel.replace("\\", "/")
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "wb") as f:
        nif.write(f)
    return rel


def furn_markers(esm, mesh):
    """MNAM of New Vegas's FURN record using this mesh with the most marker bits (low 24 bits), or None"""
    best = None
    rel = mesh.lower().removeprefix("meshes\\")
    for h, d in esp.records(esm, "FURN"):
        s = dict(esp.subrecords(d))
        if s.get("MODL", b"").rstrip(b"\0").decode("cp1252").lower() == rel and "MNAM" in s:
            m = struct.unpack("<I", s["MNAM"])[0]
            if best is None or bin(m & 0xFFFFFF).count("1") > bin(best & 0xFFFFFF).count("1"):
                best = m
    return best


def edit_record(rec, mesh, lo, hi, mnam):
    """a plugin record with MODL, OBND (and MNAM) replaced, MODT dropped; written uncompressed"""
    t = rec[:4]
    size, flags = struct.unpack_from("<II", rec, 4)
    data = rec[24:24 + size]
    if flags & esp.COMPRESSED:
        data = zlib.decompress(data[4:])
        flags &= ~esp.COMPRESSED
    out = []
    for k, v in esp.subrecords(data):
        if k == "MODT":
            continue
        if k == "MODL":
            v = esp.zstr(mesh.removeprefix("meshes\\"))
        elif k == "OBND":
            v = struct.pack("<6h", *[int(np.floor(x)) for x in lo], *[int(np.ceil(x)) for x in hi])
        elif k == "MNAM" and mnam is not None:
            v = struct.pack("<I", mnam)
        out.append((k, v))
    body = esp.pack_subs(out)
    return t + struct.pack("<II", len(body), flags) + rec[12:24] + body


def main():
    a = sys.argv[1:]
    data, nv = Path(a[0]), nv_own.Data(a[1])
    table = Path(a[a.index("--table") + 1]) if "--table" in a else TABLE
    dry = "--dry" in a
    rows = [r for r in csv.DictReader(open(table), delimiter="\t") if r["fid"] and not r["fid"].startswith("#")]
    esm = (Path(a[1]) / "FalloutNV.esm").read_bytes()
    nd = data / "NVWorkshop"
    snap = (nd / "snap.txt").read_text().splitlines()
    conn = (nd / "connect.txt").read_text().splitlines()
    pts = {}
    for line in snap + [l for l in conn if not l.startswith("#")]:
        f = line.split(" ", 2)
        if len(f) > 1:
            pts.setdefault(f[0].upper().lstrip("0"), set()).add(f[1])
    swaps, refused = {}, []
    for r in rows:
        fid = int(r["fid"], 16) & 0xFFFFFF
        extra = pts.get("%X" % fid, set()) - set(FREE_POINTS)
        if extra:
            refused.append((r["fid"], r["edid"], sorted(extra)))
            continue
        vm = r["nv_mesh"].lower()
        nif = vanilla(nv, vm, float(r.get("turn") or 0))
        lo, hi, ns, nt = mesh_info(nif)
        swaps[fid] = (vm, lo, hi, ns, nt, None if dry or "--no-copy" in a else write_copy(nif, vm, data))
    plugin = data / "NVWorkshop.esp"
    recs = read_plugin(plugin.read_bytes())
    done = 0
    out = []
    for t, rec in recs:
        fid = struct.unpack_from("<I", rec, 12)[0] & 0xFFFFFF
        if fid in swaps and t in ("STAT", "FURN"):
            mesh, lo, hi, _, _, copy = swaps[fid]
            mnam = furn_markers(esm, mesh) if t == "FURN" else None  # the vanilla FURN's markers (by its own mesh)
            if t == "FURN" and mnam is None:
                refused.append(("%06X" % fid, "", ["no New Vegas FURN uses %s" % mesh]))
                out.append((t, rec))
                continue
            rec = edit_record(rec, copy or mesh, lo, hi, mnam)
            done += 1
        out.append((t, rec))
    ok = {int(r[0], 16) & 0xFFFFFF for r in refused}
    for fid in ok:
        swaps.pop(fid, None)
    def key(line):
        f = line.split(" ")
        return (int(f[0], 16) & 0xFFFFFF if f and f[0] and f[0][0] != "#" else None), (f[1] if len(f) > 1 else "")
    snap2 = []
    for line in snap:
        k, name = key(line)
        if k in swaps and name in DROP_POINTS:
            continue
        if k in swaps and name == "@bounds":
            _, lo, hi, _, _, _ = swaps[k]
            line = "%X @bounds %.2f %.2f %.2f %.2f %.2f %.2f" % (k, *lo, *hi)
        snap2.append(line)
    pr = list(csv.reader(open(nd / "pieces.tsv"), delimiter="\t", quoting=csv.QUOTE_NONE))
    head = pr[0]
    if "nvmesh" not in head:
        head.append("nvmesh")
        for r in pr[1:]:
            r.append("")
    ci = {c: i for i, c in enumerate(head)}
    for r in pr[1:]:
        k = int(r[ci["fid"]], 16) & 0xFFFFFF
        while len(r) < len(head):
            r.append("")
        if k in swaps:
            mesh, lo, hi, ns, nt, copy = swaps[k]
            r[ci["shapes"]], r[ci["tris"]] = str(ns), str(nt)
            r[ci["size"]] = "%dx%dx%d" % tuple(np.round(hi - lo))
            r[ci["nvmesh"]] = copy or mesh
    for f, n, why in refused:
        print("  refused %s %s: %s" % (f, n, ", ".join(why)))
    print("nv_swap: %d records on New Vegas meshes, %d refused%s" % (done, len(refused), " (dry run)" if dry else ""))
    if dry:
        return
    plugin.write_bytes(esp.plugin(out, author="NV Workshop"))
    (nd / "snap.txt").write_text("\n".join(snap2) + "\n")
    conn2 = [l for l in conn if not (key(l)[0] in swaps and key(l)[1] in DROP_POINTS)]
    (nd / "connect.txt").write_text("\n".join(conn2) + "\n")
    (nd / "pieces.tsv").write_text("".join("\t".join(r) + "\n" for r in pr))  # plain: no csv escaping of paths
    for r in pr[1:]:  # the converted mesh nothing names any more
        if r[ci["nvmesh"]]:
            (data / "meshes" / "nvws" / (r[ci["edid"]].lower() + ".nif")).unlink(missing_ok=True)


if __name__ == "__main__":
    main()
