#!/usr/bin/env python3
"""costs.py: writes Data\\NVWorkshop\\costs.txt, build mode's component table (phase 1 step 3, ws_build.inc reads it).

Each converted piece costs what its Fallout 4 recipe costs, with F4's components turned into New Vegas items by the
recipe lanes' table (lanes/recipes/table.py, the calibration's draft economy) plus the rows below that table left out.
New Vegas clutter at Wolfhorn Ranch gets components by its scrap class (the scrap survey), so the clutter module can
scrap through the same table (build::GiveComponents).

New Vegas's own models in the menu (nv_menu.jsonl ids N0002...) cost their nv_recipes.jsonl row. The join: the menu id's
model (nv_pieces.jsonl), then every New Vegas base record with that model (lanes10/nv_objects.jsonl, FalloutNV.esm's
STAT, FURN, CONT, MSTT, LIGH, DOOR, ACTI, MISC and TACT), each written as an `nv` line, so CostOf prices whichever base
the menu places, and repair (0.1 of it) too. Where a base also has a clutter line, the clutter line stays (it is
what scrapping that world clutter gives). --pieces <pieces.tsv>: the converter's
manifest; a converted piece whose model is a New Vegas menu model gets the recipe under its own form id as well.

Inputs (game-derived, never in git): workshop_values.jsonl (piece fid -> recipe), f4_cobj.jsonl (recipes),
f4_index.jsonl (F4 form ids -> EDIDs), nv_index.jsonl (New Vegas items), wolfhorn_scrap_classes.jsonl, nv_menu.jsonl,
nv_pieces.jsonl, nv_recipes.jsonl, lanes10/nv_objects.jsonl.
Output (game data, never in git): costs.txt, copied into the lab's Data\\NVWorkshop\\ beside snap.txt.

  python3 costs.py [--data nvws-data/] [--out nvws-data/costs.txt] [--pieces pieces.tsv]
                   [--report nv_costs_coverage.txt]

What scrapping a built piece gives back (24 Dec; before, all of its cost): GetAdjustedScrapCount 0x140665370, called for
each part of the recipe by ForEachScrapRewardItem 0x1402280c0 through 0x1401f5540, which passes buildable = true for a
base that has no scrap recipe and can't be carried (every piece the menu builds): the count times 0.5, cut to a whole
number, and for a component (CMPO) times its scrap scalar (its GNAM global), cut again; only then turned into New Vegas
items, rounded down. Loose clutter has scrap recipes, so it isn't halved: the clutter module's own table.

Lines written:
  item <NV form id> <name>                       names for messages (FE...: the mod's own items, components_esp.py)
  <piece fid, 6 hex> <item> <count> [...]        a converted piece (low 24 bits, NVWorkshop.esp)
  scrap <piece fid> [<item> <count> ...]         what scrapping a built one gives back (no items: nothing)
  wire <item> <count>                            what stringing one wire takes
  nv <full form id> <item> <count> [...]         a New Vegas base (clutter, or a menu model: "; N0002 <edid>")
"""
import argparse
import json
import math
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "lanes" / "recipes"))
from table import RULES  # noqa: E402  (F4 components, NV EDID, divisor)

# The mod's own items (NVWS_Wood, NVWS_Cloth, NVWS_Concrete, NVWS_Plastic: MISC records in NVWorkshop.esp, written by
# components_esp.py), named with load slot FE, which the plugin resolves to the esp's slot.
from components_esp import by_edid as mod_items  # noqa: E402
import turrets_esp  # noqa: E402  (the turrets' recipes)

# Components the lanes' table leaves out (so a piece would be free of them); build mode's additions.
EXTRA = [
    (("c_Adhesive",), "WonderGlue", 3),     # glue, with the screws/gears/springs group
    (("c_Lead",), "Lead", 1),               # New Vegas has lead
    (("c_Silver", "c_Gold"), "SpareParts", 2),
    (("c_Crystal",), "ScrapElectronics", 2),
    (("c_Leather",), "LeatherBelt", 1),
    (("c_Fiberglass", "c_AntiBallisticFiber"), "NVWS_Cloth", 1),
    (("c_Cork",), "NVWS_Wood", 1),
    (("c_Concrete",), "NVWS_Concrete", 1),
    # 24 Dec: the things Fallout 4's recipes ask for as they are. New Vegas's own where it has them, else what stands
    # nearest. The crops: what New Vegas's plant in that place gives (nv_produce.jsonl; planted from its own harvest).
    (("AmmoFusionCell",), "AmmoSmallEnergyCell", 1),
    (("BiometricScanner",), "SensorModule", 1),
    (("CircuitBoardMilitary", "HighPoweredMagnet"), "Conductor", 1),
    (("Bloodpack",), "BloodPack", 1),
    (("BonesSkull", "BrahminSkull"), "SkullBrahmin", 1),   # New Vegas has no human skull or bones to pick up
    (("c_Bone",), "SkullBrahmin", 3),
    (("MeatMirelurk",), "LakelurkMeat", 1),
    (("MeatMolerat", "MoleRatTeeth"), "MoleRatMeat", 1),
    (("MeatRadstag",), "BigHornerMeat", 1),
]
# Fallout 4's harvest -> the plant whose New Vegas harvest (nv_produce.jsonl) stands for it
CROPS = {"Corn": "FloraCornStalk01", "Gourd": "FloraGourdVine01", "Melon": "FloraMelonVine01",
         "Mutfruit": "FloraMutfruit01", "Razorgrain": "FloraRazorgrain01", "Tato": "FloraTatoPlant01"}
# c_Asbestos and c_Antiseptic have no row: no piece of ours uses them (the file's header lists any part left free).

# Components' scrap scalars: Fallout4.esm's CMPO GNAM globals (ModScrapScalar_SuperCommon 1, _Full 0.5; _Uncommon,
# _Rare and _None 0). c_Bone has none; no piece has enough bone for it to matter (3 at most: 1 back, a third of a skull).
SCALAR = {"c_Steel": 1.0, "c_Wood": 1.0, "c_Cloth": 1.0, "c_Rubber": 1.0,
          "c_Concrete": 0.5, "c_Ceramic": 0.5, "c_Leather": 0.5, "c_Plastic": 0.5, "c_Bone": 1.0}
# the same for New Vegas's own models, whose recipes are written in New Vegas items (an item not here: not a component)
NV_SCALAR = {"SpareParts": 1.0, "NVWS_Wood": 1.0, "NVWS_Cloth": 1.0, "DuctTape": 1.0, "NVWS_Concrete": 0.5,
             "PlateDinnerCeramic": 0.5, "LeatherBelt": 0.5, "NVWS_Plastic": 0.5, "WonderGlue": 0.0, "Lead": 0.0,
             "ScrapElectronics": 0.0, "NukaColaBottle": 0.0, "Turpentine": 0.0, "FissionBattery": 0.0}


def back(n, scalar):
    """GetAdjustedScrapCount for a built piece's part: half, cut; a component's (scalar not None) again by its scalar"""
    n = int(n * 0.5)
    return n if scalar is None else math.floor(n * scalar)

# New Vegas clutter by scrap class (wolfhorn_scrap_classes.jsonl): what scrapping one gives.
CLUTTER = {
    "metal_debris": [("SpareParts", 2)],
    "wood_debris": [("NVWS_Wood", 2)],
    "dead_plant": [("NVWS_Wood", 1)],
    "cloth": [("NVWS_Cloth", 2)],
    "machine": [("SpareParts", 3), ("ScrapElectronics", 1)],
    "concrete": [("NVWS_Concrete", 2)],
}


def load(path):
    with open(path) as f:
        return [json.loads(l) for l in f if l.strip()]


def norm_model(m):
    m = (m or "").replace("/", "\\").lower()
    return m[7:] if m.startswith("meshes\\") else m


def nv_menu_costs(D, nv_items, pieces_tsv=None, clutter=frozenset()):
    """The New Vegas menu models' recipes, keyed by every base record with the model (and converted pieces with it)."""
    model = {d["id"]: norm_model(d["model"]) for d in load(D / "nv_pieces.jsonl")}
    recipe = {d["id"]: d.get("cost") or {} for d in load(D / "nv_recipes.jsonl")}
    by_model = {}
    for d in load(D / "lanes10" / "nv_objects.jsonl"):
        if d.get("model"):
            by_model.setdefault(norm_model(d["model"]), []).append(d)
    piece_by_model = {}
    if pieces_tsv:
        rows = [l.rstrip("\n").split("\t") for l in open(pieces_tsv, encoding="utf-8", errors="replace")]
        col = {c: i for i, c in enumerate(rows[0])}
        for row in rows[1:]:
            if len(row) > col["model"] and not row[col["status"]].startswith("skipped"):
                piece_by_model.setdefault(norm_model(row[col["model"]]), []).append(row[col["fid"]])
    r = dict(ids=0, priced=0, bases=[], pieces=[], clutter=[], no_recipe=[], no_base=[], bad_item=[])
    report, seen = [], set()
    for d in load(D / "nv_menu.jsonl"):
        mid = d["id"]
        r["ids"] += 1
        m = model.get(mid, "")
        cost = {e: int(n) for e, n in recipe.get(mid, {}).items() if int(n) > 0}
        recs = by_model.get(m, [])
        kept = [o for o in recs if o["id"] in clutter]
        r["clutter"].extend(o["id"] for o in kept)
        recs = [o for o in recs if o["id"] not in clutter]
        fids = piece_by_model.get(m, [])
        bad = [e for e in cost if e not in nv_items]
        if not cost:
            r["no_recipe"].append(mid)
            why = "no recipe"
        elif bad:
            r["bad_item"].append(mid)
            why = "no item " + ",".join(bad)
        elif not recs and not fids:
            r["no_base"].append(mid)
            why = "only clutter bases (their clutter line stays)" if kept else "no base record"
        else:
            r["priced"] += 1
            why = "ok"
            for o in recs:
                if o["id"] not in seen:  # two menu ids on one model: the first keeps it
                    seen.add(o["id"])
                    r["bases"].append((o["id"], cost, mid, o.get("e", "")))
            r["pieces"].extend((f, cost, mid) for f in fids)
        report.append("%s\t%s\t%d bases\t%d pieces\t%s\t%s" % (mid, why, len(recs), len(fids), d.get("name", ""), m))
    return r, report


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", default="nvws-data")
    ap.add_argument("--out", default=None)
    ap.add_argument("--pieces", default=None, help="the converter's pieces.tsv (fid, model columns)")
    ap.add_argument("--report", default=None, help="coverage of the New Vegas menu models, one line each")
    a = ap.parse_args()
    D = Path(a.data)
    out = Path(a.out) if a.out else D / "costs.txt"

    f4 = {d["id"]: d for d in load(D / "f4_index.jsonl")}
    cobj = {d["e"]: d for d in load(D / "f4_cobj.jsonl")}
    nv_items = {}
    for d in load(D / "nv_index.jsonl"):
        if d.get("t") in ("MISC", "ALCH", "ARMO", "WEAP", "AMMO", "BOOK", "KEYM", "INGR"):
            nv_items.setdefault(d["e"], d)
    for e, (fid, name) in mod_items().items():
        nv_items[e] = {"id": fid, "n": name, "e": e}

    produce = {d["id"][3:]: d["item"] for d in load(D / "nv_produce.jsonl") if d.get("id", "").startswith("F4:")}
    crop = {}
    for e, plant in CROPS.items():
        item = next((v for k, v in produce.items() if k.endswith(plant)), None)
        if item:
            crop[e] = item
    rules = list(RULES) + EXTRA + [((e,), item, 1) for e, item in crop.items()]

    def convert(comps, scrap=False):
        """what a recipe costs, or what scrapping the piece gives back, in New Vegas items"""
        tot, free = {}, []
        for cid, n in comps:
            e = f4.get(cid, {}).get("e", cid)
            b = e[:-6] if e.endswith("_scrap") else e
            if scrap:
                # a c_X_scrap in a recipe is an item (MISC), not a component: halved only
                n = back(n, SCALAR.get(e, 0.0) if e.startswith("c_") and not e.endswith("_scrap") else None)
            for srcs, nv, div in rules:
                if b in srcs:
                    tot[(nv, div)] = tot.get((nv, div), 0) + n
                    break
            else:
                if e in nv_items:  # an item both games have (purified water, a blood pack): 1 for 1
                    tot[(e, 1)] = tot.get((e, 1), 0) + n
                else:
                    free.append(b)
        items = {}
        for (nv, div), t in tot.items():
            items[nv] = items.get(nv, 0) + (t // div if scrap else math.ceil(t / div))
        return {k: n for k, n in items.items() if n > 0}, free

    wire, _ = convert(cobj["workshop_co_SplineEndpoint"]["comps"])  # 0005A0CB: 1 copper
    scraps = []

    pieces, used, free_all, no_recipe = [], set(), {}, []
    for d in list(load(D / "workshop_values.jsonl")) + list(turrets_esp.workshop_values()):  # + the turrets (CREA)
        r = cobj.get(d.get("recipe") or "")
        if not r:
            no_recipe.append(d["fid"])
            continue
        items, free = convert(r.get("comps", []))
        for x in free:
            free_all[x] = free_all.get(x, 0) + 1
        missing = [k for k in items if k not in nv_items]
        if missing:
            raise SystemExit("no New Vegas item %s (piece %s)" % (missing, d["fid"]))
        pieces.append((d["fid"], items))
        used.update(items)
        gives, _ = convert(r.get("comps", []), scrap=True)
        assert all(2 * n <= items.get(k, 0) for k, n in gives.items()), (d["fid"], items, gives)
        scraps.append((d["fid"], gives))
    used.update(wire)

    clutter = []
    for d in load(D / "wolfhorn_scrap_classes.jsonl"):
        give = CLUTTER.get(d.get("cls"))
        if give:
            clutter.append((d["base"], d.get("edid", ""), d["cls"], give))
            used.update(e for e, _ in give)

    nvm, nv_report = nv_menu_costs(D, nv_items, a.pieces, {c[0] for c in clutter})
    for _, items, _, _ in nvm["bases"]:
        used.update(items)
    for fid, items, _ in nvm["pieces"]:
        used.update(items)
        gives = {k: back(n, NV_SCALAR.get(k)) for k, n in items.items()}
        scraps.append((fid, {k: n for k, n in gives.items() if n > 0}))

    lines = ["# NVWorkshop build costs: tools/costs.py (game-derived: never in git)",
             "# free (no New Vegas item): " + ", ".join("%s x%d" % kv for kv in sorted(free_all.items())),
             "# the mod's own items (NVWorkshop.esp, slot FE = the esp's): " + ", ".join("%s=%s %s" % (e, *v) for e, v in sorted(mod_items().items()))]
    for e in sorted(used):
        it = nv_items[e]
        lines.append("item %s %s" % (it["id"], it.get("n") or e))
    for fid, items in pieces:
        lines.append(" ".join([fid] + ["%s %d" % (nv_items[e]["id"], n) for e, n in sorted(items.items())]))
    for base, edid, cls, give in clutter:
        lines.append(" ".join(["nv", base] + ["%s %d" % (nv_items[e]["id"], n) for e, n in give])
                     + "  ; %s %s" % (edid, cls))
    for base, items, mid, edid in nvm["bases"]:
        lines.append(" ".join(["nv", base] + ["%s %d" % (nv_items[e]["id"], n) for e, n in sorted(items.items())])
                     + "  ; %s %s" % (mid, edid))
    for fid, items, mid in nvm["pieces"]:
        lines.append(" ".join([fid] + ["%s %d" % (nv_items[e]["id"], n) for e, n in sorted(items.items())])
                     + "  ; %s" % mid)
    lines.append(" ".join(["wire"] + ["%s %d" % (nv_items[e]["id"], n) for e, n in sorted(wire.items())]))
    for fid, items in scraps:
        lines.append(" ".join(["scrap", fid] + ["%s %d" % (nv_items[e]["id"], n) for e, n in sorted(items.items())]))
    out.write_text("\n".join(lines) + "\n", encoding="cp1252", errors="surrogateescape")  # the items' names as the game has them
    if a.report:
        Path(a.report).write_text("\n".join(nv_report) + "\n")
    print("New Vegas menu models: %d ids, %d priced (%d base lines, %d converted pieces), %d bases kept their clutter "
          "line; no recipe %d, no base line %d, item not found %d"
          % (nvm["ids"], nvm["priced"], len(nvm["bases"]), len(nvm["pieces"]), len(nvm["clutter"]), len(nvm["no_recipe"]),
             len(nvm["no_base"]), len(nvm["bad_item"])))
    print("costs: %d pieces, %d clutter bases, %d items; %d pieces with no recipe; free components %s -> %s"
          % (len(pieces), len(clutter), len(used), len(no_recipe), dict(sorted(free_all.items())), out))


if __name__ == "__main__":
    main()
