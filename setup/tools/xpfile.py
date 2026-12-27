#!/usr/bin/env python3
"""xpfile.py [OUT]: writes Data\\NVWorkshop\\xp.txt, the experience the player gets for building each piece (12 Dec,
the port audit's "Building gives XP"),. Game-derived: copy it into the lab's Data\\NVWorkshop\\, never git.

Fallout 4: Workshop::PlaceCurrentReference (0x14020cda0) calls RewardWorkshopExperience (0x1401fc400) when a new
piece is placed from its recipe and its components are taken (not with bInfiniteItems). The XP is
    floor(value * fWorkshopExperienceMult + fWorkshopExperienceBase), at least 0, at most fWorkshopExperienceMax
with Fallout4.esm's 0.1, 2 and 25 (the exe's own defaults are 0.5, 0, 200), given through Actor::RewardExperience.
"value" is TESValueForm::GetFormValue (0x140169b10) of the recipe (COBJ): the sum over its required items of each
item's value times its count. An item's value: a component's (CMPO), misc item's or ammo's DATA value; a food item (crops are
planted from food) is a magic item, whose GetFormValue is MagicItem::GetCost; APPROX(food-cost): its ENIT value.

Lines: <piece fid, 6 hex> <xp> ; <edid> value <v>. A piece with no line (New Vegas's own models in the menu: no F4
recipe) gives fWorkshopExperienceBase, 2 (APPROX(nv-models): value 0) (ws_build.inc).

Inputs (game-derived): workshop_values.jsonl (piece fid -> recipe EDID), f4_cobj.jsonl (recipes' components),
f4_values.jsonl (lanes/tools/esmdump.py Fallout4.esm values: CMPO, MISC, AMMO, ALCH, INGR values).

  python3 xpfile.py [nvws-data/xp.txt]
"""
import json
import os
import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import turrets_esp  # noqa: E402  (the turrets: their F4 recipes)

D = Path(os.environ.get("NVWS_DATA", "nvws-data"))  # D9: the first-run builder's work folder
MULT, BASE, MAX = 0.1, 2.0, 25.0  # Fallout4.esm: fWorkshopExperienceMult, fWorkshopExperienceBase, fWorkshopExperienceMax


def xp(value):
    """RewardWorkshopExperience's amount for a recipe's value"""
    return min(max(math.floor(value * MULT + BASE), 0.0), MAX)


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else D / "xp.txt"
    cobj = {}
    for l in open(D / "f4_cobj.jsonl"):
        r = json.loads(l)
        cobj.setdefault(r["e"], r)
    val = {}
    for l in open(D / "f4_values.jsonl"):
        r = json.loads(l)
        val[r["id"]] = r["val"]
    lines = ["# NVWorkshop building XP: tools/xpfile.py (game-derived: never in git)", "# <fid> <xp> ; edid value"]
    n, missing = 0, set()
    for d in [json.loads(l) for l in open(D / "workshop_values.jsonl")] + list(turrets_esp.workshop_values()):
        r = cobj.get(d["recipe"])
        if not r:
            continue
        v = 0
        for item, count in r["comps"]:
            if item not in val:
                missing.add(item)
            v += val.get(item, 0) * count
        lines.append("%s %d ; %s value %d" % (d["fid"], xp(v), d["edid"], v))
        n += 1
    out.write_text("\n".join(lines) + "\n")
    print("xp: %d pieces -> %s%s" % (n, out, ("; no value for %s" % sorted(missing)) if missing else ""))


if __name__ == "__main__":
    main()
