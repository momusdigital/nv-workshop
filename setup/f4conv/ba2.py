#!/usr/bin/env python3
"""ba2: reads Fallout 4 BA2 archives (BTDX, versions 1, 7 and 8; GNRL and DX10) from the player's own Data folder.

    ba2.py list ARCHIVE [GLOB]               names in the archive (fnmatch, case-insensitive)
    ba2.py extract ARCHIVE GLOB OUTDIR       files whose names match, as loose files (DX10 entries become .dds)
    ba2.py find DATA GLOB                    which of DATA's archives hold matching names

Written from the format as documented by the modding community (no code copied). Nothing read here goes in git.
"""
import fnmatch
import struct
import sys
import zlib
from pathlib import Path

DXGI_FOURCC = {71: b"DXT1", 72: b"DXT1", 74: b"DXT3", 75: b"DXT3", 77: b"DXT5", 78: b"DXT5"}
BPP_BLOCK = {71: 8, 72: 8, 74: 16, 75: 16, 77: 16, 78: 16, 80: 8, 81: 8, 83: 16, 84: 16, 95: 16, 96: 16, 98: 16, 99: 16}
BPP_RAW = {28: 4, 29: 4, 87: 4, 88: 4, 91: 4, 61: 1, 56: 2, 49: 2}


class Entry:
    __slots__ = ("name", "offset", "packed", "size", "chunks", "dx")


class BA2:
    def __init__(self, path):
        self.path = Path(path)
        self.f = open(path, "rb")
        magic, self.version, self.kind, count, names_at = struct.unpack("<4sI4sIQ", self.f.read(24))
        if magic != b"BTDX":
            raise ValueError("%s: not a BA2" % path)
        if self.version in (2, 3):  # Starfield's longer header
            self.f.read(8 if self.version == 2 else 12)
        self.entries = []
        for _ in range(count):
            e = Entry()
            if self.kind == b"GNRL":
                _h, _ext, _d, _fl, e.offset, e.packed, e.size, _al = struct.unpack("<I4sIIQIII", self.f.read(36))
                e.chunks, e.dx = None, None
            elif self.kind == b"DX10":
                _h, _ext, _d, _u, n, _ch, hgt, wid, mips, fmt, cube, _tile = struct.unpack("<I4sIBBHHHBBBB",
                                                                                            self.f.read(24))
                e.dx = (hgt, wid, mips, fmt, cube)
                e.chunks = [struct.unpack("<QIIHHI", self.f.read(24))[:5] for _ in range(n)]
            else:
                raise ValueError("%s: unknown kind %r" % (path, self.kind))
            self.entries.append(e)
        self.f.seek(names_at)
        for e in self.entries:
            (ln,) = struct.unpack("<H", self.f.read(2))
            e.name = self.f.read(ln).decode("cp1252").replace("/", "\\")
        self.by_name = {e.name.lower(): e for e in self.entries}

    def names(self, pattern="*"):
        pat = pattern.lower().replace("/", "\\")
        return [e.name for e in self.entries if fnmatch.fnmatchcase(e.name.lower(), pat)]

    def _blob(self, offset, packed, size):
        self.f.seek(offset)
        if packed:
            return zlib.decompress(self.f.read(packed))
        return self.f.read(size)

    def read(self, name):
        e = self.by_name[name.lower().replace("/", "\\")]
        if e.dx is None:
            return self._blob(e.offset, e.packed, e.size)
        body = b"".join(self._blob(o, p, s) for o, p, s, _a, _b in e.chunks)
        return dds_header(*e.dx) + body


def dds_header(height, width, mips, fmt, cube):
    """A DDS header for a DX10 entry: the legacy FourCC for BC1-3, the DX10 extension for everything else."""
    DDSD = 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000  # caps, height, width, pixelformat, mipmapcount, linearsize
    if fmt in BPP_BLOCK:
        pitch = max(1, (width + 3) // 4) * max(1, (height + 3) // 4) * BPP_BLOCK[fmt]
    else:
        pitch = width * height * BPP_RAW.get(fmt, 4)
    caps = 0x1000 | 0x8 | 0x400000  # texture, complex, mipmap
    caps2 = 0xFE00 if cube else 0
    fourcc = DXGI_FOURCC.get(fmt, b"DX10")
    pf = struct.pack("<II4s5I", 32, 0x4, fourcc, 0, 0, 0, 0, 0)
    head = struct.pack("<4sIIIIIII", b"DDS ", 124, DDSD, height, width, pitch, 0, mips) + b"\0" * 44 + pf
    head += struct.pack("<IIIII", caps, caps2, 0, 0, 0)
    if fourcc == b"DX10":
        head += struct.pack("<IIIII", fmt, 3, 0x4 if cube else 0, 1, 0)
    return head


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    cmd = argv[0]
    if cmd == "list":
        for n in BA2(argv[1]).names(argv[2] if len(argv) > 2 else "*"):
            print(n)
    elif cmd == "extract":
        a, out = BA2(argv[1]), Path(argv[3])
        for n in a.names(argv[2]):
            p = out / n.replace("\\", "/")
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(a.read(n))
            print(p)
    elif cmd == "find":
        for ba in sorted(Path(argv[1]).glob("*.ba2")):
            try:
                hits = BA2(ba).names(argv[2])
            except ValueError as e:
                print("skip", e)
                continue
            for n in hits:
                print("%s\t%s" % (ba.name, n))
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
