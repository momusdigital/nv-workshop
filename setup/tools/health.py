#!/usr/bin/env python3
"""health.py: writes Data\\NVWorkshop\\health.txt, what each converted piece can take before it is destroyed (ws_health.inc reads
it). From Fallout4.esm's own records: a piece's DEST gives its health. A crop's own plant has nothing to hit there; its script
(WorkshopObjectScript, property DamageHelper) builds an unseen body on it with a health of its own, and destroys the plant when
that is gone: such a plant's health here is the helper's.

  python3 health.py FALLOUT4.ESM PIECES.TSV OUT        (the output is game data: never in git)

A line: <piece fid, 6 hex> <health>  ; its Fallout 4 name. A piece without a line can't be destroyed by hits, as in Fallout 4.
"""
import re
import struct
import sys
import zlib
from pathlib import Path

sys.stdout.reconfigure(encoding="utf-8")


def records(b, p, end):
    while p < end:
        t, size = b[p:p + 4], struct.unpack_from("<I", b, p + 4)[0]
        if t == b"GRUP":
            if b[p + 8:p + 12] not in (b"CELL", b"WRLD", b"DIAL", b"QUST") or struct.unpack_from("<I", b, p + 12)[0]:
                yield from records(b, p + 24, p + size)
            p += size
        else:
            yield t, struct.unpack_from("<I", b, p + 12)[0], struct.unpack_from("<I", b, p + 8)[0], b[p + 24:p + 24 + size]
            p += 24 + size


def subs(d):
    p, big = 0, None
    while p + 6 <= len(d):
        t, n = d[p:p + 4], struct.unpack_from("<H", d, p + 4)[0]
        p += 6
        if t == b"XXXX":
            big = struct.unpack_from("<I", d, p)[0]
            p += n
            continue
        n, big = (n, None) if big is None else (big, None)
        yield t, d[p:p + n]
        p += n


def main():
    esm, pieces, out = Path(sys.argv[1]).read_bytes(), Path(sys.argv[2]), Path(sys.argv[3])
    health, by_name, vmad = {}, {}, {}
    for t, fid, flags, d in records(esm, 0, len(esm)):
        if t not in (b"ACTI", b"FLOR", b"FURN", b"STAT", b"MSTT", b"CONT", b"DOOR", b"LIGH", b"TERM", b"MISC", b"SCOL"):
            continue
        if flags & 0x40000:
            d = zlib.decompress(d[4:])
        for st, s in subs(d):
            if st == b"EDID":
                by_name[s.rstrip(b"\0").decode("latin1").lower()] = fid
            elif st == b"DEST" and len(s) >= 4:
                health[fid] = struct.unpack_from("<i", s)[0]
            elif st == b"VMAD":
                vmad[fid] = s
    helpers = 0
    lines = ["# health.txt (tools/health.py): piece fid, then Fallout 4's health of it"]
    for l in open(pieces, encoding="utf-8"):
        f = l.rstrip("\n").split("\t")
        if l[0] == "#" or len(f) < 3 or not re.fullmatch("[0-9A-Fa-f]{6}", f[0]):
            continue
        fid = by_name.get(f[2].lower())
        h = health.get(fid)
        # an object property: name, type 1, status, then the object: unused, alias (-1), form id
        m = re.search(rb"\x0c\x00DamageHelper\x01.\x00\x00\xff\xff(....)", vmad.get(fid, b""), re.S)
        if m:
            h2 = health.get(struct.unpack("<I", m.group(1))[0])
            if h2:
                h, helpers = h2, helpers + 1
        if h and h > 0:
            lines.append("%s %d  ; %s" % (f[0].upper(), h, f[2]))
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("%d pieces that can be destroyed (%d plants through their helper) -> %s" % (len(lines) - 1, helpers, out))


if __name__ == "__main__":
    main()
