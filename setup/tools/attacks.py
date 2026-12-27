#!/usr/bin/env python3
"""attacks.py: writes Data\\NVWorkshop\\attacks.txt, the attacker types per settlement for live attacks (ws_attack.inc).

Inputs (game-derived, never in git): nvws-data/nv_attack_lists.jsonl (per attacker type: weak and strong leveled lists by
EDID) and nvws-data/nv_index.jsonl (EDID -> form id). The choice per settlement
was B's table T5 (nvws-data/attack_player_present_TABLES.md) for Wolfhorn Ranch: coyotes (weak list) below strength 50
and nightstalkers (strong lists) from 50; every other settlement's is D5's (SETTLEMENTS below, 20 Dec). A settlement
with no lines resolves its attacks off-screen.

One line per settlement, band and type (the plugin reads its own settlement's lines):
  @attack <settlement> <weak|strong> <type> <most> <day|night> <list form id> [...]

  python3 attacks.py [NVWS_DATA] > .../Data/NVWorkshop/attacks.txt
"""
import json
import sys
from pathlib import Path

D = Path(sys.argv[1] if len(sys.argv) > 1 else "nvws-data")
# settlement id (clutter.txt @settlement) -> band -> attacker types
# D5 (the creator, 20 Dec): every settlement, the enemies from what's around it (reviews/D5_RAIDS_DECISIONS.md, the
# draft approved), several types per band rolled each attack (ws_attack_map.h Pick). No faction with a reputation or a
# quest behind it raids ("I don't want to deal with factions right now"): the strong human attackers are Fiends and
# Vipers or Jackals, with super mutants and deathclaws; no Powder Gangers, Great Khans or Legion. Any hour, ghouls too
# (OURS(any-hour), the creator, 20 Dec; Fallout 4's ghouls come by night only: NIGHT_ONLY).
SETTLEMENTS = {
    "wolfhorn": {"weak": ["coyote"], "strong": ["nightstalker"]},
    "farmstead": {"weak": ["gecko"], "strong": ["Vipers or Jackals"]},
    "drivein": {"weak": ["gecko", "bark scorpion"], "strong": ["Vipers or Jackals"]},
    "campground": {"weak": ["coyote"], "strong": ["cazador", "Fiends"]},
    "horowitz": {"weak": ["giant rat"], "strong": ["Vipers or Jackals"]},
    "poseidon": {"weak": ["giant rat"], "strong": ["Fiends"]},
    "moleratranch": {"weak": ["giant rat"], "strong": ["Fiends"]},  # no mole rats: the ranch's are tame
    "junction15": {"weak": ["giant mantis", "coyote"], "strong": ["deathclaw"]},
    "mojavedrivein": {"weak": ["bark scorpion"], "strong": ["Vipers or Jackals"]},
    "railyard": {"weak": ["gecko"], "strong": ["Vipers or Jackals"]},
    "springmt": {"weak": ["coyote"], "strong": ["nightstalker", "super mutant"]},
    "eastpump": {"weak": ["giant mantis", "mole rat"], "strong": ["feral ghoul"]},
}
# The most that can come (24 Dec; before, a table of our own, half of Fallout 4's for people and mutants). Fallout 4's, from
# its attack quests (Fallout4.esm, the Attackers alias's ALMI): raiders 12 (001125E2), 10 (001125E3), 8 (001125A6);
# gunners 10 and 6; feral ghouls 10 (00097CC7); super mutants 6 and up to 3 hounds (00097CC6), 8 and 3 (0024918C);
# deathclaws 2 and 1; radscorpions 3; yao guai 2; mirelurks 10. How many of them: ws_attack_map.h GroupSize.
MOST = {"Vipers or Jackals": 12, "Fiends": 10, "super mutant": 8, "feral ghoul": 10, "deathclaw": 2,
        # New Vegas's own animals have no attack in Fallout 4: the most our lists were drawn up for (strength 80)
        "coyote": 8, "gecko": 7, "giant rat": 9, "mole rat": 7, "giant mantis": 6, "bark scorpion": 6, "nightstalker": 6,
        "cazador": 4}
NIGHT_ONLY = set()  # Fallout 4: {"feral ghoul"}, NightAttack on 00097CC7 alone, which waits for 22:00 to 4:00 (was 60-66)


def main():
    rows = {json.loads(l)["attacker"]: json.loads(l) for l in open(D / "nv_attack_lists.jsonl")}
    ids = {}
    for l in open(D / "nv_index.jsonl"):
        d = json.loads(l)
        if d.get("t") in ("LVLC", "LVLN"):
            ids.setdefault(d["e"], d["id"])
    print("# NVWorkshop live attacks: tools/attacks.py (game-derived: never in git)")
    print("# @attack <settlement> <weak|strong> <type> <most> <day|night> <leveled list form ids>")
    missing = []
    for sid, bands in SETTLEMENTS.items():
        for band, types in bands.items():
            for t in types:
                r = rows[t]
                lists = [ids[e] for e in r[band] if e in ids]
                missing += [e for e in r[band] if e not in ids]
                if not lists:
                    continue
                print("@attack %s %s %s %d %s %s" % (sid, band, t.replace(" ", "_"), MOST[t],
                                                     "night" if t in NIGHT_ONLY else "day", " ".join(lists)))
    if missing:
        print("attacks.py: no form id for %s" % ", ".join(missing), file=sys.stderr)


if __name__ == "__main__":
    main()
