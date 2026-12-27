#!/usr/bin/env python3
"""containers_esp.py GAME_DATA: Fallout 4's container pieces (footlocker, safe, dresser, desks, cabinets, crates, bins:
its CONT records) are containers in New Vegas too. The converter writes them as statics; this swaps each one's STAT record
in NVWorkshop.esp for a CONT with the same form id, name, bounds and mesh, empty, never respawning, with the open and
close sounds of a like container of New Vegas's. Settled pieces keep their ids, so one already built opens too.
Run after the converter's merge, any number of times (firstrun/build.py's esps step)."""
import os
import struct
import sys
import zlib
from pathlib import Path

for p in (os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[1] / "f4conv")):
    if p and p not in sys.path:
        sys.path.insert(0, p)
import nv_own  # noqa: E402
import esp  # noqa: E402  (the shared converter's plugin writer; read-only use)
from components_esp import read_plugin  # noqa: E402

# a word of the F4 editor id -> the New Vegas container whose sounds it opens with; the first that fits
LIKE = (("nukacolamachine", "VLootNukaVendingMachineGen07"), ("trash", "VLootGarbageCanUrban03Gen15"), ("meatbag", "VLootGoreBag02Gen05"), ("vending", "VLootNukaVendingMachineGen07"),
        ("cigarette", "VLootNukaVendingMachineGen07"), ("icemachine", "VLootFridgeNew01Gen15"), ("cooler", "VLootFridgeNew01Gen15"),
        ("dresser", "VLootDresserVaultGen15"), ("bureau", "VLootDresserVaultGen15"), ("wetbar", "VLootHotelWardrobeGen10"),
        ("desk", "VLootDeskWoodTop01Gen20"), ("suitcase", "VLootClothesSuitcase01Gen10"), ("footlocker", "VLootClothesSuitcase01Gen10"),
        ("trunk", "VLootClothesSuitcase01Gen10"), ("crate", "NVGSCrateContainerEmpty"), ("", "CaravanCashIsaac"))


# APPROX(nuka-door): Fallout 4's empty Nuka-Cola machine is an activator that only opens and shuts its door
# (NukaColaMachineScript: "open", "close"); New Vegas's machine has no door to open, but is a container, and so is this one
ALSO = {"Empty_NukaColaMachine"}


def conts(esm):
    """EDID -> (header, data) of the containers LIKE names"""
    want, out = {e for _, e in LIKE}, {}
    p = 24 + struct.unpack_from("<I", esm, 4)[0]
    while p < len(esm):
        size = struct.unpack_from("<I", esm, p + 4)[0]
        if esm[p + 8:p + 12] == b"CONT":
            q = p + 24
            while q < p + size:
                h = esm[q:q + 24]
                n = struct.unpack_from("<I", h, 4)[0]
                d = esm[q + 24:q + 24 + n]
                if struct.unpack_from("<I", h, 8)[0] & esp.COMPRESSED:
                    d = zlib.decompress(d[4:])
                e = dict(esp.subrecords(d))["EDID"][:-1].decode("latin1")
                if e in want:
                    out[e] = (h, d)
                q += 24 + n
        p += size
    missing = want - set(out)
    if missing:
        raise ValueError("FalloutNV.esm has no container %s" % ", ".join(sorted(missing)))
    return out


def main():
    data = Path(sys.argv[1])
    p = data / "NVWorkshop.esp"
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    lines = (data / "NVWorkshop" / "pieces.tsv").read_text(encoding="utf-8", errors="replace").splitlines()
    cols = lines[0].split("\t")
    rows = [dict(zip(cols, l.split("\t"))) for l in lines[1:]]
    want = {int(r["fid"], 16): r for r in rows if r["type"] == "CONT" or r["f4edid"] in ALSO}
    label = {}
    for l in (data / "NVWorkshop" / "menu.tsv").read_text(encoding="cp1252").splitlines()[1:]:
        t = l.split("\t")
        for f in t[4].split(","):
            label.setdefault(int(f, 16), t[3])
    src = conts(esm)
    out, n = [], 0
    for t, r in read_plugin(p.read_bytes()):
        fid = struct.unpack_from("<I", r, 12)[0]
        row = want.get(fid & 0xFFFFFF)
        if t in ("STAT", "ACTI", "CONT") and row:
            have = dict(esp.subrecords(r[24:]))
            like = src[next(e for w, e in LIKE if w in row["f4edid"].lower())]
            snd = {k: v for k, v in esp.subrecords(like[1]) if k in ("SNAM", "QNAM")}
            subs = [("EDID", have["EDID"]), ("OBND", have["OBND"]),
                    ("FULL", label.get(fid & 0xFFFFFF, "Container").encode("cp1252", "replace") + b"\0"),
                    ("MODL", have["MODL"]), ("DATA", struct.pack("<Bf", 0, 0.0))]  # flags 0: doesn't respawn
            subs += [(k, snd[k]) for k in ("SNAM", "QNAM") if k in snd]
            body = esp.pack_subs(subs)
            r = b"CONT" + struct.pack("<III", len(body), 0, fid) + like[0][16:24] + body
            t, n = "CONT", n + 1
        out.append((t, r))
    if n != len(want):
        raise ValueError("%d of %d container pieces found in NVWorkshop.esp" % (n, len(want)))
    p.write_bytes(esp.plugin(out, author="NV Workshop"))
    print("containers_esp: %d pieces are containers" % n)


if __name__ == "__main__":
    main()
