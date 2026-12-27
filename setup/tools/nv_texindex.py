#!/usr/bin/env python3
"""nv_texindex.py VANILLA_DATA OUT.tsv: every vanilla New Vegas mesh (in the game's own BSAs, nv_own.py) and the texture paths it names,
found by a scan of the file's strings (no NIF parse: fast, and enough to say which textures the game's own meshes use).
One row per mesh: mesh path, then its textures joined by ','. Game-derived: keep the output off git (a test machine).
assets.py's B choices and asset_check.py read it: a texture New Vegas's own meshes use is one texture packs cover.
"""
import os
import re
import sys
from pathlib import Path

import nv_own  # noqa: E402

TEX = re.compile(rb"(?i)(?:data\\)?(?:textures\\)?[a-z0-9_ \-\\.]{2,160}?\.dds")


def main():
    root, out = Path(sys.argv[1]), sys.argv[2]
    rows = {}
    for a in nv_own.Data(root).arcs:
        for low, (full, _s, _a) in a.files.items():
            if not low.endswith(".nif") or "\\lod\\" in low:
                continue
            try:
                b = a.read(full)
            except Exception:  # noqa: BLE001
                continue
            tex = set()
            for m in TEX.finditer(b):
                t = m.group(0).decode("latin1").lower().replace("/", "\\")
                if t.startswith("data\\"):
                    t = t[5:]
                if not t.startswith("textures\\"):
                    t = "textures\\" + t
                tex.add(t)
            rows[low] = tex  # later archives win, as the game loads them
    with open(out + ".tmp", "w") as f:  # OUT is whole or not there: the setup's next run takes what it finds
        for m in sorted(rows):
            f.write("%s\t%s\n" % (m, ",".join(sorted(rows[m]))))
        f.flush()
        os.fsync(f.fileno())
    os.replace(out + ".tmp", out)
    print("nv_texindex: %d meshes, %d textures named" % (len(rows), len(set().union(*rows.values()))))


if __name__ == "__main__":
    main()
