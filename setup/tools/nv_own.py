#!/usr/bin/env python3
"""nv_own.py: the two games' own files, by the names of their archives. Everything about how a piece looks reads through here,
so that a player's texture pack, mesh replacer or another mod's archive never gets into what the setup builds: the pieces name
New Vegas's own texture paths, and a pack then covers them in the game. (bsa.Data and F4Data take loose files first, and bsa.Data
every archive in the folder.) The load order's records (settlement_scan.py, border_esp.py's land) are another matter: those are
read from the player's own plugins.

  Data(data)     New Vegas's archives; a path of ours (\\nvws\\) comes from DATA itself
  F4Data(f4)     Fallout 4's archives
  root(data)     New Vegas's Data folder: NVWS_NV (firstrun/build.py builds away from it), else DATA (a lab's folder has both)
  ansi(b)        text the games wrote: plugin names, paths
  name(b)        an item's name from a record, for our tables: the game's own letters, whatever language it is in
A missing or damaged archive ends the setup with its name.
"""
import os
import struct
import sys
from pathlib import Path

sys.path.insert(0, os.environ.get("NVWS_F4CONV") or str(Path(__file__).resolve().parents[1] / "f4conv"))
import ba2  # noqa: E402
import bsa  # noqa: E402

# the looks' archives, a later one first when two hold a file; "Meshes2": the archive decompressors players use split the first
LOOKS = ["CaravanPack - Main.bsa", "ClassicPack - Main.bsa", "DeadMoney - Main.bsa", "Fallout - Meshes.bsa", "Fallout - Meshes2.bsa",
         "Fallout - Textures.bsa", "Fallout - Textures2.bsa", "GunRunnersArsenal - Main.bsa", "HonestHearts - Main.bsa",
         "LonesomeRoad - Main.bsa", "MercenaryPack - Main.bsa", "OldWorldBlues - Main.bsa", "TribalPack - Main.bsa", "Update.bsa"]
BASE = [n for n in LOOKS if n.startswith("Fallout - ")]  # what every player has: no DLC is needed (asset_check.py)
VOICES = ["Fallout - Voices1.bsa"]
NEEDED = {"Fallout - Meshes.bsa", "Fallout - Textures.bsa", "Fallout - Textures2.bsa", "Fallout - Voices1.bsa"}
F4 = ["Fallout4 - Interface.ba2", "Fallout4 - Materials.ba2", "Fallout4 - Meshes.ba2", "Fallout4 - MeshesExtra.ba2"] + \
     ["Fallout4 - Textures%d.ba2" % i for i in range(1, 10)]


def root(data):
    return Path(os.environ.get("NVWS_NV") or data)


def ansi(b):
    """bytes as the PC the game runs on reads them; never an error (cp1252 has five bytes without a letter)"""
    return b.decode("mbcs", "replace") if sys.platform == "win32" else b.decode("cp1252", "surrogateescape")


def to_ansi(s):
    return s.encode("mbcs", "replace") if sys.platform == "win32" else s.encode("cp1252", "surrogateescape")


def name(b):
    """A name out of a record (FULL). A German, Polish or Russian New Vegas has its own letters there, in its own code page and with
    nothing that says which: every byte is kept, and name_bytes() gives the same ones back for a table or a record of ours."""
    return b.split(b"\0")[0].decode("cp1252", "surrogateescape")


def name_bytes(s):
    return s.encode("cp1252", "surrogateescape")


def order(path=None):
    """the player's load order as build.py wrote it (NVWS_ORDER: order.txt), or None"""
    path = path or os.environ.get("NVWS_ORDER")
    return [l for l in Path(path).read_text(encoding="utf-8", errors="surrogateescape").splitlines() if l] if path else None


def archives(folder, names, needed, reader):
    have = {p.name.lower(): p for p in Path(folder).iterdir()}
    out = []
    for n in names:
        p = have.get(n.lower())
        if p is None:
            if n in needed:
                sys.exit("%s isn't in %s: let the game's launcher (Steam, GOG or Epic) verify its files, then run this again." % (n, folder))
            continue
        try:
            a = reader(p)
            if max(end(a)) > p.stat().st_size:
                raise ValueError("it is cut short")
            out.append(a)
        except (ValueError, IndexError, struct.error, OSError, MemoryError) as e:  # (UnicodeDecodeError is a ValueError)
            sys.exit("%s can't be read (%s): let the game's launcher (Steam, GOG or Epic) verify its files, then run this again."
                     % (p, e))
    return out


def end(arc):
    """where each file of an archive ends, and (just opened) its list of names"""
    if isinstance(arc, bsa.BSA):
        return [at + (size & 0x3FFFFFFF) for _n, size, at in arc.files.values()] + [0]
    n = len(arc.entries[-1].name)  # the last name, cut short or not: read again from its length
    at = arc.f.tell() - n
    arc.f.seek(at - 2)
    return [c[0] + (c[1] or c[2]) for e in arc.entries for c in (e.chunks or [(e.offset, e.packed, e.size)])] + [at + struct.unpack("<H", arc.f.read(2))[0]]


class Data(bsa.Data):
    def __init__(self, data, names=LOOKS):
        self.root = Path(data)
        self.arcs = archives(root(data), names, NEEDED, bsa.BSA)

    def read(self, name):
        name = name.replace("/", "\\")
        if "\\nvws\\" in name.lower():
            return (self.root / name.replace("\\", "/")).read_bytes()
        for a in reversed(self.arcs):
            if name.lower() in a.files:
                return a.read(name)
        raise FileNotFoundError(name)


class F4Data:
    def __init__(self, folder):
        self.arcs = archives(folder, F4, F4, ba2.BA2)

    def has(self, name):
        return any(name.replace("/", "\\").lower() in a.by_name for a in self.arcs)

    def read(self, name):
        name = name.replace("/", "\\").lower()
        for a in self.arcs:
            if name in a.by_name:
                return a.read(name)
        raise FileNotFoundError(name)
