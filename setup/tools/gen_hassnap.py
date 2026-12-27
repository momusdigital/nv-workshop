#!/usr/bin/env python3
"""gen_hassnap.py LAB: which converted pieces Fallout 4 says have snap points, into the lab's
Data/NVWorkshop/hassnap.txt (game data: never in git, as snap.txt).

Workshop::HasSnapPoints (0x1401ff400, decompiled 20 Dec) is true when one of the nif's BSConnectPoint::Parents points
has the parent "WorkshopConnectPoints". Wall decor (pictures, flags, signs) has only P-WS-AutoPlace with an empty
parent: no snap points, so CheckStackItem (0x14020fb20) links it to whatever it settled on without a snap. snap.txt and
connect.txt keep the points but not their parents, so this reads each piece's F4 nif again (the player's own files,
~/f4pa/game/Data, read only) and parses the points' sized strings straight from the bytes: connect point names are
written inline in the Parents block, each after its parent (u32 length, chars).

A line: <piece form id, low 24 bits hex> <1 has snap points | 0 none>. Pieces whose nif has no connect points at all
get 0. Run (stdlib + the shared f4conv's BA2 reader):

  python3 gen_hassnap.py GAME/Data
"""
import os
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nv_own  # noqa: E402

PARENT = b"WorkshopConnectPoints"


def points(b):
    """(name, parent) for each connect point written in the nif"""
    out = []
    for m in re.finditer(rb"P-[A-Za-z0-9_\-]+", b):
        s, name = m.start(), m.group(0)
        if s < 8 or struct.unpack_from("<I", b, s - 4)[0] != len(name):
            continue
        parent = None
        for k in range(0, 80):
            o = s - 8 - k
            if o < 0:
                break
            if struct.unpack_from("<I", b, o)[0] == k and all(32 <= c < 127 for c in b[o + 4:s - 4]):
                parent = b[o + 4:s - 4]
                break
        out.append((name.decode(), parent))
    return out


def main():
    lab = sys.argv[1]
    # D9: a folder (the first-run builder's OUT, with the converter's pieces.tsv) instead of a lab's name
    data = Path(lab)
    f4 = nv_own.F4Data(os.environ.get("F4DATA", str(Path.home() / "f4pa" / "game" / "Data")))
    rows = [l.split("\t") for l in (data / "pieces.tsv").read_text().splitlines()[1:]]
    out, n, yes, unknown = [], 0, 0, 0
    for r in rows:
        if len(r) < 5 or not r[4]:
            continue
        try:
            b = f4.read("meshes\\" + r[4])
        except Exception:  # noqa: BLE001  (a model the data doesn't have: no line, the plugin's own rule then)
            continue
        n += 1
        pts = points(b)
        unknown += sum(1 for _, p in pts if p is None)
        has = any(p == PARENT for _, p in pts)
        yes += has
        out.append("%s %d" % (r[0].lstrip("0") or "0", 1 if has else 0))
    (data / "hassnap.txt").write_text("# piece has-snap-points (gen_hassnap.py; F4 Workshop::HasSnapPoints)\n" +
                                      "\n".join(out) + "\n")
    print("hassnap: %d pieces read, %d with snap points, %d points of unknown parent: %s" % (
        n, yes, unknown, data / "hassnap.txt"))


if __name__ == "__main__":
    main()
