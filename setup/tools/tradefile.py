#!/usr/bin/env python3
"""tradefile.py: writes Data\\NVWorkshop\\trade.txt, the store pieces (phase 3 traders, ws_trade.inc reads it).

Input (game-derived, never in git): workshop_values.jsonl (lanes/tools/workshop_values.py, from Fallout4.esm's own
records: each store's VendorIncome property and its vendor type). Output (game data, never in git): trade.txt, copied
into the lab's Data\\NVWorkshop\\ (lab_sync.sh).

  python3 tradefile.py [--data nvws-data/] [--out nvws-data/trade.txt]

A line: <piece fid, 6 hex> <vendor type> <level> <VendorIncome>
  vendor type: F4's WorkshopParent VendorTypes index: 0 general (misc), 1 armor, 2 weapons, 3 bar, 4 clinic, 5 clothing
  level: 0..2, F4's VendorLevel (the piece's 01/02/03; level 0 is the property's default, so not in the record)
"""
import argparse
import json
import re
from pathlib import Path

TYPES = {"general": 0, "armor": 1, "weapon": 2, "bar": 3, "clinic": 4, "clothing": 5}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", default="nvws-data")
    ap.add_argument("--out")
    a = ap.parse_args()
    d = Path(a.data)
    out = Path(a.out) if a.out else d / "trade.txt"
    lines = ["# trade.txt (tools/tradefile.py): piece fid, vendor type (0 general 1 armor 2 weapons 3 bar 4 clinic "
             "5 clothing), level 0-2, F4's VendorIncome"]
    n = 0
    for l in open(d / "workshop_values.jsonl"):
        v = json.loads(l)
        t = v.get("vendor_type")
        if t not in TYPES or not v.get("vendor_income"):
            continue
        m = re.search(r"(\d\d)(Counter)?$", v["f4edid"])
        level = int(m.group(1)) - 1 if m else 0
        lines.append("%s %d %d %g  ; %s" % (v["fid"], TYPES[t], max(0, min(level, 2)), v["vendor_income"], v["edid"]))
        n += 1
    out.write_text("\n".join(lines) + "\n")
    print(n, "stores ->", out)


if __name__ == "__main__":
    main()
