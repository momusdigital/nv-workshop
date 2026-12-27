#!/usr/bin/env python3
"""bsa: reads New Vegas BSA archives (version 104) from the player's own Data folder.

    bsa.py list ARCHIVE [GLOB]
    bsa.py extract ARCHIVE GLOB OUTDIR

Written from the format as documented by the modding community (no code copied). Nothing read here goes in git.
"""
import fnmatch
import struct
import sys
import zlib
from pathlib import Path


class BSA:
    def __init__(self, path):
        self.path = Path(path)
        self.f = open(path, "rb")
        (magic, ver, off, self.flags, nfold, nfile, _lfold, lfile, _ff) = struct.unpack("<4sIIIIIIII", self.f.read(36))
        if magic != b"BSA\0" or ver not in (103, 104):
            raise ValueError("%s: not a v103/104 BSA" % path)
        self.f.seek(off)
        folders = [struct.unpack("<QII", self.f.read(16))[1] for _ in range(nfold)]
        recs = []
        for count in folders:
            n = self.f.read(1)[0]
            folder = self.f.read(n)[:-1].decode("cp1252")
            for _ in range(count):
                _h, size, at = struct.unpack("<QII", self.f.read(16))
                recs.append((folder, size, at))
        names = self.f.read(lfile).split(b"\0")
        self.files = {}
        for (folder, size, at), name in zip(recs, names):
            full = folder + "\\" + name.decode("cp1252")
            self.files[full.lower()] = (full, size, at)

    def names(self, pattern="*"):
        pat = pattern.lower().replace("/", "\\")
        return [v[0] for k, v in self.files.items() if fnmatch.fnmatchcase(k, pat)]

    def read(self, name):
        full, size, at = self.files[name.lower().replace("/", "\\")]
        compressed = bool(self.flags & 0x4) ^ bool(size & 0x40000000)
        size &= 0x3FFFFFFF
        self.f.seek(at)
        if self.flags & 0x100:  # file data starts with the file's path
            n = self.f.read(1)[0]
            self.f.read(n)
            size -= n + 1
        blob = self.f.read(size)
        if compressed:
            return zlib.decompress(blob[4:])
        return blob


class Data:
    """A New Vegas Data folder: loose files first, then the archives (later archives win, as the game loads them)."""

    def __init__(self, root):
        self.root = Path(root)
        self.arcs = []
        for p in sorted(self.root.glob("*.bsa")):
            try:
                self.arcs.append(BSA(p))
            except ValueError:
                pass

    def read(self, name):
        loose = self.root / name.replace("\\", "/")
        if loose.is_file():
            return loose.read_bytes()
        for a in reversed(self.arcs):
            if name.lower().replace("/", "\\") in a.files:
                return a.read(name)
        raise FileNotFoundError(name)


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    a = BSA(argv[1])
    if argv[0] == "list":
        for n in a.names(argv[2] if len(argv) > 2 else "*"):
            print(n)
    elif argv[0] == "extract":
        for n in a.names(argv[2]):
            p = Path(argv[3]) / n.replace("\\", "/")
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(a.read(n))
            print(p)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
