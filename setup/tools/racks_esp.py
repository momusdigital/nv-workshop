#!/usr/bin/env python3
"""racks_esp.py GAME_DATA: what the bobblehead stand and the magazine racks show (plugin/ws_racks.inc). Fallout 4's
BobbleheadStandContainerScript and MagazineRackContainerScript put the item itself at one of the mesh's 20 nodes; ours is
an activator of NVWorkshop.esp, 0xFA00..0xFADF, with the item's own New Vegas mesh and textures, "Take <item>".

  magazines   every ALCH of the player's loaded masters whose model is New Vegas's own and in clutter\\magazine
  bobbleheads every MISC in clutter\\bobblehead, and, APPROX(snow-globes), New Vegas's own collectables, in clutter\\snowglobes

Out: the records, meshes\\nvws\\show\\*.nif (the item's mesh, standing still: its own would fall off the rack), and
NVWorkshop\\racks.txt: "node PIECE KIND x y z m00..m22" and "item MASTER ID RECORD KIND WIDTH". The nodes are read from the
player's Fallout 4 (F4DATA, as firstrun/build.py sets it). Idempotent. Needs pyffi. Game-derived output: never in git."""
import io
import os
import struct
import sys
import tempfile
import zlib
from pathlib import Path

for q in (str(Path(__file__).resolve().parent), os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[1] / "f4conv")):
    if q and q not in sys.path:
        sys.path.append(q)
import nv_own  # noqa: E402
import esp  # noqa: E402
from components_esp import read_plugin  # noqa: E402

RANGE = (0xFA00, 0xFAE0)
RACKS = [("000805", "head", "SetDressing\\Bobbleheads\\Bobblehead_Stand01.nif", "BobbleHeadDummy"),
         ("00083B", "mag", "SetDressing\\MagazineRack\\MagRackWorkshop.nif", "MagPlacement_"),
         ("00083C", "mag", "SetDressing\\MagazineRack\\MagRackWorkshop02.nif", "MagPlacement_")]
KINDS = (("ALCH", "clutter\\magazine\\", "mag", 0.9), ("MISC", "clutter\\bobblehead\\", "head", 1.0),
         ("MISC", "clutter\\snowglobes\\", "head", 0.85))  # scaled to the racks' pitch
MASTERS = ["FalloutNV.esm", "Fallout3.esm"]  # then the rest


def masters(data):
    listed = nv_own.order()
    have = {p.name.lower(): p for p in nv_own.root(data).iterdir() if p.suffix.lower() == ".esm"}
    have = {n: p for n, p in have.items() if listed is None or n in {l.lower() for l in listed}}
    first = [have.pop(m.lower()) for m in MASTERS if m.lower() in have]
    return first + sorted(have.values())


def items(data):
    """(master, low id, name, model, kind, scale); a record a master only overrides belongs to its own master"""
    out = []
    for p in masters(data):
        b = p.read_bytes()
        n = struct.unpack_from("<I", b, 4)[0]
        own = sum(t == "MAST" for t, _ in esp.subrecords(b[24:24 + n]))
        for rtype in ("ALCH", "MISC"):
            for h, d in esp.records(b, rtype):
                s = dict(reversed(esp.subrecords(d)))
                m = s.get("MODL", b"\0")[:-1].decode("cp1252", "replace").lower().replace("/", "\\")
                fid = esp.form_id(h)
                for t, folder, kind, scale in KINDS:
                    if t == rtype and m.startswith(folder) and fid >> 24 == own and s.get("FULL", b"\0")[:-1]:
                        out.append((p.name, fid & 0xFFFFFF, s["FULL"][:-1], m, kind, scale))
    return out


def still(raw, scale, out):
    """the item's mesh as a thing that stands: no physics of its own, no animation; its size, (low, high)"""
    from pyffi.formats.nif import NifFormat as N
    d = N.Data()
    d.read(io.BytesIO(raw))
    root = d.roots[0]
    lo, hi = [9e9] * 3, [-9e9] * 3
    for g in root.tree():
        if isinstance(g, N.NiTriBasedGeom):
            m = g.get_transform(root)
            for v in g.data.vertices:
                w = v * m
                for i, c in enumerate((w.x, w.y, w.z)):
                    lo[i], hi[i] = min(lo[i], c * scale), max(hi[i], c * scale)
        if type(g).__name__ in ("bhkRigidBody", "bhkRigidBodyT"):
            g.motion_system, g.quality_type, g.mass = 7, 1, 0.0  # fixed
            g.layer = g.layer_copy = 1                           # a static's
            for r in range(1, 4):
                setattr(g.inertia, "m_%d%d" % (r, r), 0.0)
    for c in root.children:
        if c is not None:
            c.scale *= scale
            for k in "xyz":
                setattr(c.translation, k, getattr(c.translation, k) * scale)
    f = io.BytesIO()
    d.write(f)
    out.write_bytes(f.getvalue())
    return lo, hi


def nodes(f4):
    import f4nif
    data, out = nv_own.F4Data(f4), []
    for piece, kind, mesh, name in RACKS:
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "rack.nif"
            p.write_bytes(data.read("Meshes\\" + mesh))
            _, have = f4nif.read(p)
        at = [have[k] for k in sorted(have) if k.startswith(name)]
        if len(at) != 20:
            raise ValueError("%s has %d places, not 20" % (mesh, len(at)))
        for x in at:
            R = x.R
            if kind == "mag":  # F4's lie with the top at -X, New Vegas's at +Y; both face +Z
                R = [[r[1], -r[0], r[2]] for r in R]  # (a bobblehead faces +Y in both games)
            out.append("node %s %s %.2f %.2f %.2f " % (piece, kind, *x.t) + " ".join("%.4f" % v for r in R for v in r))
    return out


def main():
    data = Path(sys.argv[1])
    f4 = os.environ.get("F4DATA")
    if not f4:
        raise SystemExit("racks_esp: F4DATA isn't set (Fallout 4's Data folder)")
    top = int(os.environ.get("MOD_INDEX", "01"), 16) << 24
    text = ["# racks.txt (tools/racks_esp.py): the places on the racks and what they show"] + nodes(f4)
    folder = data / "meshes" / "nvws" / "show"
    folder.mkdir(parents=True, exist_ok=True)
    files, new, made = nv_own.Data(data), [], {}
    left = []
    for master, low, name, model, kind, scale in items(data):
        if RANGE[0] + len(new) >= RANGE[1]:
            print("racks_esp: more than %d items to show: the rest are kept unseen" % (RANGE[1] - RANGE[0]))
            break
        out = Path(model).name if "\\" not in model else model.rsplit("\\", 1)[1]
        if model not in made:
            try:
                raw = files.read("meshes\\" + model)
            except FileNotFoundError:  # another mod's item: its mesh isn't New Vegas's own
                left.append(model)
                continue
            made[model] = still(raw, scale, folder / out)
        lo, hi = made[model]
        rec = RANGE[0] + len(new)
        body = esp.pack_subs([("EDID", esp.zstr("NVWS_Show%02X" % (rec & 0xFF))),
                              ("OBND", struct.pack("<6h", *[int(v) - 1 for v in lo], *[int(v) + 1 for v in hi])),
                              ("FULL", name + b"\0"), ("MODL", esp.zstr("nvws\\show\\" + out)), ("XATO", b"Take " + name + b"\0")])
        new.append(("ACTI", b"ACTI" + struct.pack("<III", len(body), 0, top | rec) + struct.pack("<II", 0, 15) + body))
        text.append("item %s %06X %04X %s %.1f" % (master.replace(" ", "?"), low, rec, kind, hi[0] - lo[0]))
    p = data / "NVWorkshop.esp"
    kept = [(t, r) for t, r in read_plugin(p.read_bytes())
            if not RANGE[0] <= (struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF) < RANGE[1]]
    p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
    (data / "NVWorkshop" / "racks.txt").write_text("\n".join(text) + "\n")
    print("racks_esp: %d records kept, %d things to show, %d of other mods' left out" % (len(kept), len(new), len(left)))


if __name__ == "__main__":
    main()
