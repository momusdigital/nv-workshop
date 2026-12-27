#!/usr/bin/env python3
"""gen_navmesh.py DATA [ESM]: how people walk on and round each piece, from Fallout 4 itself (game data: never in git, as
boxes.txt). DATA/NVWorkshop/navcut.txt: the boxes Fallout 4 cuts the ground's navmesh with (Havok layer 49, NAVCUT, in the
piece's nif; f4_havok.py reads them), a line a box: <piece> x0 y0 z0 x1 y1 z1.
DATA/NVWorkshop/navmesh.txt: the walkable part of each piece. Its base form in Fallout4.esm carries a small navmesh of its
own when people may walk on it (subrecord NVNM: floors, stairs, foundations, prefabs, outer walls); a piece without one is
only in the way. The plugin's settlement navmesh (ws_navbuild.inc) walks on these triangles and on nothing else of a piece.
A line: <piece form id, low 24 bits hex> x0 y0 z0 x1 y1 z1 x2 y2 z2 (a triangle, the piece's own space; Fallout 4's
units are New Vegas's here: the converter doesn't scale).

NVNM, version 15: u32 version, u32 form flags, 8 bytes of parent, u32 vertices x 12 bytes, u32 triangles x 21 bytes
(u16 v[3], u16 n[3], f32, u8, u16 flags, u16 cover).

  NIFPATH's python: python3 gen_navmesh.py ~/nvws-build/Data [ESM] [--jobs N]        (ESM: $F4DATA/Fallout4.esm, else ~/f4c/game/Data)
"""
import os
import struct
import sys
import zlib
from pathlib import Path

import crew

TYPES = {b"STAT", b"FURN", b"ACTI", b"CONT", b"DOOR", b"MSTT", b"SCOL", b"TERM", b"LIGH", b"FLOR"}


def subs(d):
    """a record's subrecords (XXXX carries the size of a long one)"""
    o, out, big = 0, {}, None
    while o + 6 <= len(d):
        t, n = d[o:o + 4], struct.unpack_from("<H", d, o + 4)[0]
        if t == b"XXXX":
            big = struct.unpack_from("<I", d, o + 6)[0]
            o += 6 + n
            continue
        if big is not None:
            n, big = big, None
        out.setdefault(t.decode("latin1"), d[o + 6:o + 6 + n])
        o += 6 + n
    return out


def records(b):
    """the base objects' records: (form id, subrecords); esmdump.py's walk, which can't be imported (it runs as it loads)"""
    o = 24 + struct.unpack_from("<I", b, 4)[0]
    while o < len(b):
        size = struct.unpack_from("<I", b, o + 4)[0]
        if b[o + 8:o + 12] in TYPES:
            q = o + 24
            while q < o + size:
                n, flags, fid = struct.unpack_from("<III", b, q + 4)
                d = b[q + 24:q + 24 + n]
                yield fid, subs(zlib.decompress(d[4:]) if flags & 0x40000 else d)
                q += 24 + n
        o += size


def triangles(d):
    ver = struct.unpack_from("<I", d, 0)[0]
    if ver != 15:
        raise ValueError("NVNM version %d" % ver)
    n = struct.unpack_from("<I", d, 16)[0]
    V = [struct.unpack_from("<3f", d, 20 + 12 * i) for i in range(n)]
    o = 20 + 12 * n
    m = struct.unpack_from("<I", d, o)[0]
    out = []
    for i in range(m):
        t = struct.unpack_from("<3H", d, o + 4 + 21 * i)
        flags = struct.unpack_from("<H", d, o + 4 + 21 * i + 17)[0]
        out.append((flags, [V[k] for k in t]))
    return out


def main():
    data = Path(sys.argv[1]) / "NVWorkshop"
    esm = Path(sys.argv[2]) if len(sys.argv) > 2 and sys.argv[2] != "--jobs" else Path(os.environ.get("F4DATA", str(Path.home() / "f4c/game/Data"))) / "Fallout4.esm"
    b = esm.read_bytes()
    nav = {}
    for _fid, m in records(b):
        if "NVNM" in m and "EDID" in m:
            nav[m["EDID"].rstrip(b"\0").decode("cp1252").lower()] = triangles(m["NVNM"])
    rows = [l.split("\t") for l in (data / "pieces.tsv").read_text().splitlines()[1:]]
    lines, n = [], 0
    for r in rows:
        ts = nav.get(r[2].lower())
        if not ts:
            continue
        n += 1
        for _flags, t in ts:
            lines.append("%s %s" % (r[0].lstrip("0"), " ".join("%.1f" % c for v in t for c in v)))
    (data / "navmesh.txt").write_text("# piece x0 y0 z0 x1 y1 z1 x2 y2 z2: Fallout 4's own navmesh of it, a triangle a line (gen_navmesh.py)\n" + "\n".join(lines) + "\n")
    print("navmesh: %d of %d pieces walked on (%d forms carry a navmesh), %d triangles" % (n, len(rows), len(nav), len(lines)))
    navcut(data)


def cuts(job):
    fid, model = job
    import f4_havok
    import f4_piece
    import gen_boxes
    import numpy as np
    try:
        got = [s for s in f4_havok.piece_collision(f4_piece.read(model)) if s["layer"] == 49]
    except Exception as e:  # noqa: BLE001
        return fid, [], "%s: %s" % (model, e)
    return fid, [b for s in got for b in gen_boxes.slabs(np.asarray(s["V"] if "V" in s else s["T"].reshape(-1, 3), float),
                                                        0.0, gen_boxes.CUT)], None


def navcut(out):
    lines = (out / "pieces.tsv").read_text().splitlines()
    rows = [dict(zip(lines[0].split("\t"), l.split("\t"))) for l in lines[1:]]
    with crew.pool(crew.jobs(min(8, os.cpu_count() or 1))) as pool:
        got = pool.map(cuts, [(r["fid"], r["model"]) for r in rows if r.get("model")], 8)
    for _, _, e in got:
        if e:
            print("navcut:", e)
    boxes = ["%s %.1f %.1f %.1f %.1f %.1f %.1f" % (fid.lstrip("0"), *b) for fid, bs, _ in got for b in bs]
    (out / "navcut.txt").write_text("# piece x0 y0 z0 x1 y1 z1: Fallout 4's NAVCUT collision, a box a line (gen_navmesh.py)\n" + "\n".join(boxes) + "\n")
    print("navcut: %d pieces, %d boxes" % (sum(1 for _, b, _ in got if b), len(boxes)))


if __name__ == "__main__":
    main()
