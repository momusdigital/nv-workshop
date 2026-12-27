#!/usr/bin/env python3
"""raidquest_esp.py DATA: the quest whose objectives mark a settlement under attack while the player is away (24 Dec).

Fallout 4's raid quests show objective 10 with the settlement as its target at stage 20 (the attack on, the player away)
and complete or drop it at stage 1000. Here one quest carries an objective per settlement of clutter.txt, aimed at the
settlement's own map marker (New Vegas's references), its number the marker's id, so neither depends on the table's order.
The plugin shows and ends them (ws_raidquest.inc). Record 0xFE00 of NVWorkshop.esp; a rerun replaces it.
"""
import os
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent / "lanes")]
import greeting_esp as g  # noqa: E402  its plugin reader and record writer

QUEST = 0xFE00
FLAGS = 0x11  # Start Game Enabled, as 37 of New Vegas's own quests with objectives
LINE = re.compile(r"^@settlement\s+(\S+)\s+([0-9A-Fa-f]+)\s+(.*)$")


def settlements(data):
    out = []
    for line in (data / "NVWorkshop" / "clutter.txt").read_text(encoding="cp1252", errors="replace").splitlines():
        m = LINE.match(line)
        if m and int(m.group(2), 16) >> 24 == 0:  # FalloutNV.esm, the plugin's first master
            out.append((int(m.group(2), 16), m.group(3).strip()))
    return out


def quest(sites, mod_index):
    subs = [("EDID", g.esp.zstr("NVWSRaids")), ("FULL", g.esp.zstr("Settlements Under Attack")),
            ("DATA", struct.pack("<BB2xf", FLAGS, 55, 0.0))]
    for marker, name in sites:
        subs += [("QOBJ", struct.pack("<i", marker)), ("NNAM", g.esp.zstr("Defend %s" % name)),
                 ("QSTA", struct.pack("<IB3x", marker, 0))]
    return g.record("QUST", (mod_index << 24) | QUEST, g.esp.pack_subs(subs))


def main():
    data = Path(sys.argv[1])
    p = data / "NVWorkshop.esp"
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    kept = [(t, r) for t, r in g.read_plugin(p.read_bytes()) if struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF != QUEST]
    sites = settlements(data)
    p.write_bytes(g.esp.plugin(kept + [("QUST", quest(sites, mod_index))], author="NV Workshop"))
    print("raidquest_esp: %d records kept, the raid quest with %d objectives" % (len(kept), len(sites)))


if __name__ == "__main__":
    main()
