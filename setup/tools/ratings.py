#!/usr/bin/env python3
"""ratings.py: writes Data\\NVWorkshop\\ratings.txt, the settlement ratings of every converted piece (phase 2, ws_settlers.inc
reads it).

Input (game-derived, never in git): workshop_values.jsonl, made by lanes/tools/workshop_values.py straight from
Fallout4.esm's own records (each piece's actor-value properties and keywords). Output (game data, never in git):
ratings.txt, copied into the lab's Data\\NVWorkshop\\ beside costs.txt.

  python3 ratings.py [--data nvws-data/] [--out nvws-data/ratings.txt]

A line: <piece fid, 6 hex> then pairs, only the ones that apply:
  food N  water N  safety N  beds N  happy N  radio N    F4's ratings (food 0.5 or 1 a crop, a hand pump 3 water, a
  scavenge N                                             guard post 2, the recruitment beacon radio 1, the scavenging
                                                         station scavenge 2: WorkshopRatingScavengeGeneral)
  work 1    needs a settler to count (F4's WorkshopWorkObject: crops, guard posts, stalls); beds are flagged bed instead
  power 1   needs power to count (F4's WorkshopCanBePowered with a rating: purifiers, traps, the beacon)
  bed 1     a settler's bed (F4's IsSleepFurniture)
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import turrets_esp  # noqa: E402  (the turrets: safety, power)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", default="nvws-data")
    ap.add_argument("--out")
    a = ap.parse_args()
    d = Path(a.data)
    out = Path(a.out) if a.out else d / "ratings.txt"
    n = 0
    lines = ["# ratings.txt (tools/ratings.py): piece fid, then F4's ratings and flags"]
    for v in [json.loads(l) for l in open(d / "workshop_values.jsonl")] + list(turrets_esp.workshop_values()):
        kw = set(v.get("keywords", []))
        bed = "IsSleepFurniture" in kw or v.get("beds", 0) > 0
        pairs = [(k, v.get(src, 0)) for k, src in (("food", "food"), ("water", "water"), ("safety", "safety"),
                                                    ("beds", "beds"), ("happy", "happiness_bonus"))]
        pairs.append(("radio", v.get("raw", {}).get("WorkshopRatingRadio", 0)))
        pairs.append(("scavenge", v.get("raw", {}).get("WorkshopRatingScavengeGeneral", 0)))
        pairs = [(k, x) for k, x in pairs if x]
        rated = any(k in ("food", "water", "safety", "radio", "happy", "scavenge") for k, _ in pairs)
        if "WorkshopWorkObject" in kw and not bed:
            pairs.append(("work", 1))
        if "WorkshopCanBePowered" in kw and rated:
            pairs.append(("power", 1))
        if bed:
            pairs.append(("bed", 1))
        if not pairs:
            continue
        lines.append("%s %s  ; %s" % (v["fid"], " ".join("%s %g" % p for p in pairs), v["edid"]))
        n += 1
    out.write_text("\n".join(lines) + "\n")
    print(n, "pieces ->", out)


if __name__ == "__main__":
    main()
