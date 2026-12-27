#!/usr/bin/env python3
"""stores.py: writes Data\\NVWorkshop\\stores.txt, the item sets of the workbench's real food, water and scrap
(STORES_REAL.md 3.2; ws_stores.inc reads it).

Input (game-derived, never in git): FalloutNV.esm (each ALCH's EDID, FULL and ENIT flags), nv_index.jsonl (the items' form
ids), nv_produce.jsonl (each food or water piece's harvest item, by EDID), ratings.txt (the pieces that rate food or water)
and costs.txt (the building components). An item is never looked up by its name, which is in the player's language; the names
here are for whoever reads the table. Output (game data, never in git): stores.txt, copied into the lab's Data\\NVWorkshop\\ beside
costs.txt and ratings.txt.

  python3 stores.py [--data nvws-data/] [--out nvws-data/stores.txt]

Lines:
  @food FORMID        the food set: what settlers eat and an attack takes (F4's WorkshopConsumeFood keyword)
  @water FORMID       the water set (WorkshopConsumeWater)
  @scrap FORMID       the scrap set: costs.txt's components (WorkshopConsumeScavenge FLST 00061C0D's stand-in)
  @produce PIECE ITEM a food piece's harvest (PIECE: its base's fid, 6 hex, as ratings.txt); F4's food types
  @fallback ITEM      ProduceFood's fallback (LVLI 00026832's stand-in): the rated crops' distinct harvests
  @waterout ITEM      what water production adds (LVLI 00026833's stand-in): Purified Water
  @scavenge ITEM W    what scavenging adds (LVLI 00026839 through the recipes' component table), one item per unit,
                      weight W

The food set: every ALCH with ENIT's food flag (0x02), less the water items, alcohol, the two Nuka-Cola flavours and
the cannibal items (F4 keeps ObjectTypeAlcohol, ObjectTypeDrink, ObjectTypeNukaCola apart from ObjectTypeFood), plus
any rated crop's harvest without the flag. Invariant (asserted): every item production can add is in its set, so the
port's counts and the crate never drift.
"""
import argparse
import json
import struct
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nv_own  # noqa: E402

WATER = {"000151A3": "Purified Water", "000151A4": "Dirty Water", "00143FF1": "Irradiated Water"}
WATER_OUT = "000151A3"
# judgement calls (STORES_REAL O3; reviewed by Opus B)
NOT_FOOD = {
    # alcohol (F4 ObjectTypeAlcohol)
    "000151A1": "Scotch", "001673D6": "Jake Juice", "00032C75": "Whiskey", "00122B4A": "Dixon's Whiskey",
    "00143FEF": "Irradiated Scotch", "00143FE1": "Irradiated Whiskey", "00032C74": "Vodka", "0003404A": "Wine",
    "00118356": "Drugged Wine", "00115EB1": "Absinthe", "00015197": "Beer", "00143FDE": "Irradiated Beer",
    "000E2F6A": "Atomic Cocktail",
    # Nuka-Cola flavours (F4 ObjectTypeNukaCola)
    "000E2F6D": "Nuka-Cola Quartz", "000E2F6C": "Nuka-Cola Victory",
    # cannibal food (Strange Meat: human meat, as Human Flesh; O3, Opus B)
    "0015EACF": "Human Remains", "0003404F": "Human Flesh", "0002E376": "Strange Meat",
}
# F4's scavenging list (LVLI 00026839 WorkshopProduceScavenge): of ten rolls six are LLI_Scavenge_Common (0024708D), three
# LLI_Scavenge_Uncommon (0024708E), one LLI_Scavenge_Rare (0024708F); each of those is even over its entries, counted here
# by the component they give (a junk item of that component, or its plain scrap)
F4_SCAVENGE = (
    (6, {"c_Steel": 7, "c_Wood": 5, "c_Ceramic": 2, "c_Cloth": 2, "c_Concrete": 2, "c_Leather": 2, "c_Rubber": 2,
         "c_Plastic": 2, "c_Bone": 1}),
    (3, {"c_Adhesive": 2, "c_Aluminum": 2, "c_AntiBallisticFiber": 1, "c_Copper": 2, "c_Cork": 2, "c_Fiberglass": 2,
         "c_Gears": 2, "c_Glass": 2, "c_Lead": 2, "c_Oil": 2, "c_Screws": 2, "c_Springs": 2, "c_Fertilizer": 2}),
    (1, {"c_Antiseptic": 2, "c_Asbestos": 2, "c_Circuitry": 2, "c_Crystal": 2, "c_FiberOptics": 2, "c_Gold": 2,
         "c_NuclearMaterial": 2, "c_Silver": 2}),
)
# the recipes' items that scavenging can add (costs.py's rules name them by EDID); the rest of those rules is food or crafted
SCAVENGED = {"SpareParts", "WonderGlue", "ScrapElectronics", "DuctTape", "NukaColaBottle", "PlateDinnerCeramic", "Turpentine",
             "FissionBattery", "NVWS_Wood", "Lead", "NVWS_Cloth", "NVWS_Plastic", "NVWS_Concrete", "LeatherBelt"}
NOT_SCRAP = {"0000000F", "00015199"}  # Bottle Cap, Fresh Carrot (costs.txt items that aren't components)


def records(path, want):
    """(formid, flags, subrecords) of every `want` record in the ESM's top group (FNV: 24-byte headers)."""
    data = Path(path).read_bytes()
    out = []

    def walk(off, end):
        while off < end:
            typ = data[off:off + 4]
            size = struct.unpack_from("<I", data, off + 4)[0]
            if typ == b"GRUP":
                label = data[off + 8:off + 12]
                gtype = struct.unpack_from("<i", data, off + 12)[0]
                if gtype != 0 or label == want:
                    walk(off + 24, off + size)
                off += size
                continue
            flags, fid = struct.unpack_from("<II", data, off + 8)
            body = data[off + 24:off + 24 + size]
            if typ == want:
                if flags & 0x00040000:
                    body = zlib.decompress(body[4:])
                subs, p = {}, 0
                while p + 6 <= len(body):
                    st = body[p:p + 4].decode("latin-1")
                    ss = struct.unpack_from("<H", body, p + 4)[0]
                    subs.setdefault(st, body[p + 6:p + 6 + ss])
                    p += 6 + ss
                out.append((fid, flags, subs))
            off += 24 + size

    # the TES4 header record first, then the groups
    hsize = struct.unpack_from("<I", data, 4)[0]
    walk(24 + hsize, len(data))
    return out


def scavenge(index):
    """[(item, weight)]: F4_SCAVENGE through the recipes' component table (costs.py); the four components with no New
    Vegas item (bone, antiseptic, asbestos, fertilizer) are left out"""
    from costs import EXTRA, RULES, mod_items
    ids = {e: fid for e, (fid, _name) in mod_items().items()}
    for l in open(index):
        r = json.loads(l)
        if r["t"] == "MISC":
            ids.setdefault(r["e"], r["id"])
    item_of = {c: ids[nv] for srcs, nv, _ in list(RULES) + EXTRA for c in srcs if nv in SCAVENGED}
    w = {}
    for rolls, comps in F4_SCAVENGE:
        for c, n in comps.items():
            if c in item_of:
                w[item_of[c]] = w.get(item_of[c], 0) + rolls * n * 400 // sum(comps.values())  # 400: 25 and 16 divide it
    return sorted(w.items(), key=lambda kv: -kv[1])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", default="nvws-data")
    ap.add_argument("--out")
    ap.add_argument("--esm", help="FalloutNV.esm (default DATA/esm/FalloutNV.esm; D9's builder gives the player's)")
    a = ap.parse_args()
    d = Path(a.data)
    out = Path(a.out) if a.out else d / "stores.txt"

    alch = {}  # EDID -> (fid hex, name, food flag)
    for fid, _flags, s in records(Path(a.esm) if a.esm else d / "esm" / "FalloutNV.esm", b"ALCH"):
        enit = s.get("ENIT", b"")
        food = len(enit) >= 5 and bool(enit[4] & 0x02)
        alch[nv_own.name(s.get("EDID", b""))] = ("%08X" % fid, nv_own.name(s.get("FULL", b"")), food)
    by_fid = {v[0]: (k, v[1], v[2]) for k, v in alch.items()}
    missing = [n for f, n in {**NOT_FOOD, **WATER}.items() if f not in by_fid]
    if missing:
        sys.exit("FalloutNV.esm has no %s: it isn't the game's own file" % ", ".join(missing))

    rated = {}  # ratings.txt: piece fid -> (edid, {kind: value})
    for l in open(d / "ratings.txt"):
        if l.startswith("#") or not l.strip():
            continue
        body, _, edid = l.partition(";")
        t = body.split()
        kv = dict(zip(t[1::2], (float(x) for x in t[2::2])))
        rated[t[0].upper()] = (edid.strip(), kv)
    produce = {}  # piece EDID -> harvest EDID (nv_produce ids "F4:EDID" are the converted pieces)
    for l in open(d / "nv_produce.jsonl"):
        r = json.loads(l)
        if r["id"].startswith("F4:"):
            produce[r["id"][3:]] = r["item"]

    food_pieces = []  # (piece fid, harvest fid), ratings.txt order
    for pf, (edid, kv) in rated.items():
        if kv.get("food", 0) > 0:
            item = produce.get(edid)
            assert item in alch, "food piece %s (%s): no harvest item in nv_produce/FalloutNV.esm" % (pf, edid)
            food_pieces.append((pf, alch[item][0]))
        if kv.get("water", 0) > 0:
            assert produce.get(edid, "WaterPurified") == "WaterPurified", "water piece %s: %s" % (pf, produce.get(edid))

    food = []
    dropped = []
    for edid, (fid, name, flag) in sorted(alch.items(), key=lambda kv: kv[1][0]):
        if not flag:
            continue
        if fid in WATER or fid in NOT_FOOD:
            dropped.append((fid, name))
            continue
        food.append((fid, name))
    have = {f for f, _ in food}
    for _pf, item in food_pieces:  # a harvest without the food flag still counts as food (invariant)
        if item not in have:
            food.append((item, by_fid[item][1]))
            have.add(item)
    fallback = []
    for _pf, item in food_pieces:
        if item not in fallback:
            fallback.append(item)

    names = {}
    scrap = []
    for l in open(d / "costs.txt", encoding="cp1252", errors="surrogateescape"):
        t = l.split(None, 2)
        if len(t) >= 2 and t[0] == "item":
            names[t[1]] = t[2].strip() if len(t) > 2 else ""
            if t[1] not in NOT_SCRAP and t[1] not in have:
                scrap.append(t[1])  # (what a crop or a trap costs may be food: it stays food. Until 24 Dec it was both, the
                                    # plugin took the last line, and a harvest went to the scrap)

    # the invariant: everything production adds is in its set
    assert all(i in have for i in fallback), "a harvest outside the food set"
    assert WATER_OUT in WATER
    assert not (have | set(WATER)) & set(scrap), "an item in two sets"
    scav = scavenge(d / "nv_index.jsonl")
    assert all(i in scrap for i, _ in scav), "a scavenge item outside the scrap set"

    L = ["# stores.txt (tools/stores.py): the workbench's real food, water and scrap (STORES_REAL.md 3.2)",
         "# food %d, water %d, scrap %d; %d food pieces; left out of food: %s" % (
             len(food), len(WATER), len(scrap), len(food_pieces), ", ".join(n for _, n in dropped))]
    L += ["@food %s ; %s" % f for f in food]
    L += ["@water %s ; %s" % (f, n) for f, n in WATER.items()]
    L += ["@scrap %s ; %s" % (f, names.get(f, "")) for f in scrap]
    L += ["@produce %s %s ; %s" % (pf, it, by_fid[it][1]) for pf, it in food_pieces]
    L += ["@fallback %s ; %s" % (it, by_fid[it][1]) for it in fallback]
    L += ["@waterout %s ; Purified Water" % WATER_OUT]
    L += ["@scavenge %s %d ; %s" % (it, w, names.get(it, "")) for it, w in scav]
    out.write_text("\n".join(L) + "\n", encoding="cp1252", errors="surrogateescape")
    print("food %d, water %d, scrap %d, produce %d, fallback %d -> %s" % (len(food), len(WATER), len(scrap),
                                                                          len(food_pieces), len(fallback), out))


if __name__ == "__main__":
    main()
