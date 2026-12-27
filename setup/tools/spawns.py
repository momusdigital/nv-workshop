#!/usr/bin/env python3
"""spawns.py: writes Data\\NVWorkshop\\spawns.txt, the hostile actors placed inside each settlement's area, which the
plugin keeps disabled while the settlement is the player's (D2, the creator 20 Dec: no hostile spawns inside a claimed
area; ws_settlements.inc ClearSpawns). Game-derived: never in git.

Inputs: clutter.txt (each settlement's @area: centre, radius, height band), mojave_refs.jsonl (tools/settlement_scan.py:
every reference in the Mojave, as the labs' load order leaves it) and FalloutNV.esm for the actors' AI data. Hostile:
the actor's aggression (AIDT byte 0) is 1 or more, read through its template when the base takes its AI data from one
(ACBS template flag 0x10: the leveled list's first entry, recursively). Unaggressive ones stay (the ranch's tame mole
rats, ravens, a prospector).

  python3 spawns.py CLUTTER MOJAVE_REFS FALLOUTNV_ESM > .../Data/NVWorkshop/spawns.txt

One line per actor: @nospawn <settlement> <ref> <base EDID> <aggression>
"""
import json
import math
import os
import struct
import sys
from pathlib import Path

for p in (os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[1] / "f4conv")):
    if p and p not in sys.path:
        sys.path.insert(0, p)
import esp  # noqa: E402  the shared converter's plugin reader


def areas(clutter):
    out, cur = {}, None
    for line in open(clutter, encoding="latin1"):
        t = line.split()
        if t and t[0] == "@settlement":
            cur = t[1]
        elif t and t[0] == "@area" and cur:
            out[cur] = tuple(float(x) for x in t[1:6])
    return out


def aggression(esm, fid, depth=0):
    """the actor base's aggression, through its template when it takes its AI data from one; None if unreadable"""
    if depth > 6:
        return None
    for t in ("NPC_", "CREA", "LVLN", "LVLC"):
        try:
            _, d = esp.find_record(esm, t, fid)
        except Exception:
            continue
        subs = list(esp.subrecords(d))
        if t in ("LVLN", "LVLC"):
            first = next((v for k, v in subs if k == "LVLO"), None)
            return aggression(esm, struct.unpack_from("<I", first, 4)[0], depth + 1) if first else None
        get = dict(subs)
        acbs, tplt, aidt = get.get("ACBS"), get.get("TPLT"), get.get("AIDT")
        tflags = struct.unpack_from("<H", acbs, 22)[0] if acbs and len(acbs) >= 24 else 0
        if tplt and tflags & 0x10:
            return aggression(esm, struct.unpack_from("<I", tplt)[0], depth + 1)
        return aidt[0] if aidt else None
    return None


# livestock stays whatever its AI data says (Mole Rat Ranch's BrahminWasteland reads aggression 2, 20 Dec: brahmin
# don't attack the player, and F4 keeps a settlement's brahmin)
KEEP = ("Brahmin",)


def main():
    clutter, refs, esmp = sys.argv[1:4]
    sys.stdout.reconfigure(encoding="latin1")  # the @file lines go through byte for byte
    esm = open(esmp, "rb").read()
    ar = areas(clutter)
    print("# NVWorkshop hostile spawns inside the settlements' areas: tools/spawns.py (game-derived: never in git)")
    print("# @nospawn <settlement> <ref> <base EDID> <aggression> | @file slot name (which file an id's slot is, as clutter.txt)")
    for line in open(clutter, encoding="latin1"):
        if line.startswith("@file "):
            print(line.rstrip("\n"))
    seen = {}
    for line in open(refs):
        d = json.loads(line)
        if d["t"] not in ("ACHR", "ACRE") or d.get("disabled"):
            continue
        x, y, z = d["pos"]
        for sid, (cx, cy, r, z0, z1) in ar.items():
            if math.hypot(x - cx, y - cy) <= r and z0 - 500 <= z <= z1 + 500:
                b = int(d["base"], 16)
                if b not in seen:
                    seen[b] = aggression(esm, b)
                a = seen[b]
                name = d.get("edid") or ""
                if a is not None and a >= 1 and not any(k.lower() in name.lower() for k in KEEP):
                    print("@nospawn %s %s %s %d" % (sid, d["id"], d.get("edid") or d["base"], a))
                else:
                    print("# kept %s %s %s aggression %s" % (sid, d["id"], d.get("edid") or d["base"], a))


if __name__ == "__main__":
    main()
