#!/usr/bin/env python3
"""check.py DATA PIECES: is a finished build whole? (firstrun/build.py's last step before anything goes into the player's Data.)
  - every table of TABLES is there with lines in it;
  - every piece of PIECES (the pieces step's json files) was converted, and has its line in pieces.tsv;
  - every mesh a record of NVWorkshop.esp names is there, ours or New Vegas's own;
  - each of our meshes has the size its own block table says, and each texture it names is there;
  - each of our textures has the size its own header says.
Prints what is wrong and exits 1."""
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import nv_own  # noqa: E402
import esp  # noqa: E402

# what the plugin reads from Data\\NVWorkshop; the least number of lines with something in them
TABLES = {"attacks.txt": 12, "border.txt": 12, "boxes.txt": 500, "clutter.txt": 1000, "connect.txt": 1000, "costs.txt": 300,
          "dropproxy.txt": 300, "hassnap.txt": 500, "health.txt": 20, "icons.txt": 300, "levers.txt": 8, "menu.tsv": 200, "navcut.txt": 10,
          "navmesh.txt": 100, "pieces.tsv": 500, "power.txt": 20, "racks.txt": 60, "ratings.txt": 50, "snap.txt": 1000,
          "snapprops.txt": 50, "spawns.txt": 2, "stores.txt": 50, "trade.txt": 5, "use.txt": 5, "xp.txt": 10}
TEX = re.compile(rb"(?i)[a-z0-9_ .\-\\/]{4,160}?\.dds")
BLOCK = {b"DXT1": 8, b"DXT3": 16, b"DXT5": 16}


def nif_size(b):
    """the size a New Vegas nif's own header gives it"""
    o = b.index(b"\n") + 1 + 4 + 1 + 4
    n, = struct.unpack_from("<I", b, o)
    o += 8
    for _ in range(3):
        o += 1 + b[o]
    t, = struct.unpack_from("<H", b, o)
    o += 2
    for _ in range(t):
        o += 4 + struct.unpack_from("<I", b, o)[0]
    o += 2 * n
    sizes = sum(struct.unpack_from("<%dI" % n, b, o))
    o += 4 * n
    s, = struct.unpack_from("<I", b, o)
    o += 8
    for _ in range(s):
        o += 4 + struct.unpack_from("<I", b, o)[0]
    o += 4 + 4 * struct.unpack_from("<I", b, o)[0] + sizes
    return o + 4 + 4 * struct.unpack_from("<I", b, o)[0]


def dds_size(b):
    h, w = struct.unpack_from("<II", b, 12)
    mips = max(1, struct.unpack_from("<I", b, 28)[0])
    block, bits = BLOCK.get(b[84:88]), struct.unpack_from("<I", b, 88)[0]
    dims = [(max(1, w >> i), max(1, h >> i)) for i in range(mips)]
    return 128 + sum(((x + 3) // 4) * ((y + 3) // 4) * block if block else x * y * bits // 8 for x, y in dims)


def problems(data, pieces):
    bad = []
    nv = {n for a in nv_own.Data(data).arcs for n in a.files}
    ours = {p.relative_to(data).as_posix().replace("/", "\\").lower(): p for d in ("meshes", "textures") for p in (data / d).rglob("*") if p.is_file()}
    for name, least in TABLES.items():
        p = data / "NVWorkshop" / name
        n = sum(1 for l in p.read_bytes().splitlines() if l.strip() and not l.startswith(b"#")) if p.exists() else -1
        if n < least:
            bad.append("%s has %d lines, %d at least" % (name, n, least) if n >= 0 else "%s is missing" % name)
    if (data / "NVWorkshop" / "pieces.tsv").exists():
        lines = [l.split("\t") for l in (data / "NVWorkshop" / "pieces.tsv").read_text(encoding="utf-8").splitlines()]
        e, s = lines[0].index("f4edid"), lines[0].index("status")
        have = {r[e]: r[s] for r in lines[1:]}
        bad += ["the piece %s: %s" % (p.stem, have.get(p.stem, "not converted")) for p in sorted(pieces.glob("*.json"))
                if not have.get(p.stem, "").startswith(("ok", "skipped"))]
    if not (data / "NVWorkshop.esp").exists():
        return bad + ["NVWorkshop.esp is missing"]
    from components_esp import read_plugin
    for t, r in read_plugin((data / "NVWorkshop.esp").read_bytes()):
        if t in ("CELL", "DIAL"):
            continue
        subs = esp.subrecords(r[24:])
        for k, v in subs:
            if k == "MODL" and v.rstrip(b"\0"):
                m = "meshes\\" + v.rstrip(b"\0").decode("cp1252", "replace").lower()
                if m not in ours and m not in nv and t != "ARMO":
                    bad.append("%s names %s, which isn't there" % (dict(subs).get("EDID", b"?").rstrip(b"\0").decode("cp1252", "replace"), m))
    for n, p in sorted(ours.items()):
        b = p.read_bytes()
        try:
            want = nif_size(b) if n.endswith(".nif") else dds_size(b) if n.endswith(".dds") else len(b)
        except (struct.error, ValueError, IndexError):
            want = -1
        if want != len(b):
            bad.append("%s is damaged (%d bytes, %d by its header)" % (n, len(b), want))
        if n.endswith(".nif"):
            for m in {m.lower().replace(b"/", b"\\").decode("latin1") for m in TEX.findall(b)}:
                m = m.removeprefix("data\\").lstrip("\\")
                m = m if m.startswith("textures\\") else "textures\\" + m
                if m not in ours and m not in nv:
                    bad.append("%s names %s, which isn't there" % (n, m))
    return bad


if __name__ == "__main__":
    got = problems(Path(sys.argv[1]), Path(sys.argv[2]))
    for l in got[:40]:
        print("  " + l)
    print("check: %s" % ("%d things wrong" % len(got) if got else "the build is whole"))
    sys.exit(1 if got else 0)
