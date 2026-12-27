#!/usr/bin/env python3
"""junk_table.py: New Vegas's loose junk (MISC items) -> Fallout 4 components, through each item's F4 twin (11 Dec),
for scrapping loose junk (the clutter session's ws_clutter.inc / clutterfile.py).

Every MISC in FalloutNV.esm and the DLC masters is matched to an F4 MISC (f4_misc_components.json: Fallout4.esm's MISC
with their components, CVPA), in this order, first hit wins:
  edid    the same EDID (case ignored)
  model   the same model file name (TinCan01.nif in both)
  manual  MANUAL below: New Vegas EDID regex -> F4 EDID, picked by hand (what the item is, not what it's called)
New Vegas items that are already the economy's scrap (COMPONENT_ITEMS: wonderglue, a fission battery, ...) are
"component": never broken down. Junk F4 has no twin for gets HAND components (match "hand").
  name    the EDIDs' words alike once digits and words like Empty, Dirty, NV are dropped (BigPot01 ~ BigPot02)
Items that aren't junk (SKIP: notes, holotapes, keys, recipes, quest items, money, snow globes, mod kits, ...) are
listed with match "skip" and no yield. An F4 component that is itself a junk item is opened up to its own components.

The yield in New Vegas items goes through the same table as the build costs (lanes/recipes/table.py RULES plus
costs.py EXTRA: New Vegas item = ceil(total of its F4 components / divisor)), so scrapping a tin can and building
with its scrap use one economy. Components with no New Vegas item (bone, asbestos, antiseptic, ...) are listed, not
given.

Outputs (game-derived: never git),:
  nvws-data/nv_junk_components.tsv  one row per New Vegas MISC:
      file, id (FormID in that file), edid, name, match, f4 twin EDID, F4 components ("c_Steel 2, c_Screws 1"),
      New Vegas yield ("00031944 1 0002210A 1": item id, count), components with no New Vegas item
  nvws-data/nv_junk_clutter.txt      the matched ones as clutter.txt lines (base = the item's runtime
      FormID with FalloutNV.esm at 00 and the DLC masters in their usual order, 01..):
      @baseyield <base> <item> <count> ... | @baselabel <base> <text>

  python3 tools/junk_table.py [--esm DIR] [--data nvws-data/]
"""
import argparse
import json
import math
import ntpath
import re
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent / "lanes" / "recipes"))
sys.path.insert(0, str(HERE.parents[1] / "fnv-modlab" / "f4conv"))
import esp  # noqa: E402  (the shared plugin reader; read-only use)
import nv_own  # noqa: E402
from table import RULES  # noqa: E402
from costs import EXTRA  # noqa: E402
from components_esp import by_edid as mod_items  # noqa: E402

# The masters in the order a New Vegas game loads them (FalloutNV.esm 00, then the DLC): the runtime FormID's top byte
MASTERS = ["FalloutNV.esm", "DeadMoney.esm", "HonestHearts.esm", "OldWorldBlues.esm", "LonesomeRoad.esm",
           "GunRunnersArsenal.esm", "ClassicPack.esm", "MercenaryPack.esm", "TribalPack.esm", "CaravanPack.esm"]

# Not junk: no yield. Regexes on the EDID, then on the model path.
SKIP_EDID = re.compile(r"^(Recipes|Schematics|L38Upgrade|Note|.*Holo(tape|disk)|.*Key(Card)?\d*$|.*Key[A-Z]|.*Password|"
                       r"Bobblehead|Snowglobe|Caps001|.*Money|.*Chip$|.*Ticket|.*Deck$|.*Egg$|.*Hide$|.*Blood$|"
                       r"WeapNVMod|.*ModKit|.*Casing|.*Hull|.*Primer|.*Powder|.*Lead$|Jar|.*Pass(Card)?\d*$|"
                       r"VMQ|VMS|VFS|VCG|VDS|VHD|VRRC|VCas|VLasVegas|NVDLC0\dQuest|DLC0\dQuest|MS\d|CG\d|NCR\w*Dogtag|"
                       r"\w*Dogtag|.*Contract|.*Letter|.*Journal|.*Map$|.*Book\w*Unique)", re.I)
SKIP_MODEL = re.compile(r"\\(questitems|holodisk|bobblehead|snowglobes|money|modkits|shellcasingsphysics|books)\\", re.I)

# Picked by hand (11 Dec): New Vegas EDID regex -> F4 twin EDID (f4_misc_components.json), for junk the automatic
# matches miss. What the thing is decides: a dented pot is F4's pot, a 9-volt battery is F4's.
MANUAL = [
    (r"^Bucket", "MetalBucket"),
    (r"^TinCan|^Can\d|Tincan", "TinCan01"),
    (r"Plate(Dinner)?(Tin|Metal)|^Plate0\d|TinPlate|DinnerPlate", "Plate_02_Dinner"),
    (r"Plate.*Ceramic|CeramicPlate|^Plate.*China", "PlateCeramic01_White_Dirty"),
    (r"Kettle", "PlayerHouse_TeaKettle01"),
    (r"CoffeePot", "CoffeePot01"),
    (r"PanCooking|FryingPan|^Pan\d", "PlayerHouse_Ruin_PotsFryingPan01"),
    (r"Spatula", "Spatula"),
    (r"Ladle", "Ladle"),
    (r"BigPot|CookingPot|PotCooking|^Pot\d|SaucePan|PressureCooker", "CookingPot01"),
    (r"CuttingBoard|BoardCutting", "CuttingBoard"),
    (r"Bowl(?!ing)", "Bowl_Generic"),
    (r"Ashtray", "Ashtray01"),
    (r"Tray", "CafeteriaTray"),
    (r"WhiskeyBottle|Whiskey.*Empty", "BottleEmptyWhiskey01"),
    (r"Beer.*(Bottle|Empty)", "BeerBottleEmpty01"),
    (r"Wine.*(Bottle|Empty)", "BottleEmptyWine01"),
    (r"Vodka.*(Bottle|Empty)", "BottleEmptyVodka01"),
    (r"Bottle.*Empty|Empty.*Bottle|BottleEmpty|^Bottle\d|Bottle0\d|SSBottle|Sarsaparilla.*Bottle", "BottleEmpty01"),
    (r"MilkBottle", "MilkBottleEmpty"),
    (r"Wrench", "Wrench01"),
    (r"Hammer", "Hammer01"),
    (r"Screwdriver", "ScrewDriver01"),
    (r"Pliers|Tongs", "SmithingToolTongs01"),
    (r"Saw\d|HandSaw", "SmithingToolSaw01"),
    (r"Shovel", "Shovel01"),
    (r"^Rake|Pitchfork|^Hoe", "Hoe"),
    (r"Broom", "Broom01"),
    (r"Mop", "Mop"),
    (r"Plunger", "Plunger"),
    (r"Clipboard", "Clipboard01"),
    (r"Fork\d|^Fork$|Silverware.*Fork|Spork", "Fork_02_StainlessSteel"),
    (r"Knife\d|^Knife$|Silverware.*Knife|ButterKnife", "Knife_02_StainlessSteel"),
    (r"Spoon", "Spoon_02_StainlessSteel"),
    (r"Teacup", "Teacup01"),
    (r"Cup|Mug", "CoffeeCup01"),
    (r"Pitcher", "GlassPitcher01"),
    (r"Shot ?Glass|^Glass\d|DrinkingGlass", "ShotGlass01"),
    (r"Toaster", "Toaster_01_PostWar"),
    (r"Typewriter", "Typewriter"),
    (r"Telephone|^Phone", "Telephone01"),
    (r"OilLamp|Lantern", "OilLamp_Off"),
    (r"Lamp", "PlayerHouse_Ruin_Lamp01"),
    (r"Light ?bulb", "Lightbulb"),
    (r"DeskFan|^Fan\d", "DeskFanOffice01"),
    (r"Clock|Timer", "AlarmClock"),
    (r"Camera", "Camera"),
    (r"Globe\d|^Globe$", "Globe01"),
    (r"Microscope", "Microscope"),
    (r"Hot ?plate", "HotPlate"),
    (r"Vase", "Vase01"),
    (r"BowlingBall", "BowlingBall01"),
    (r"BowlingPin", "BowlingPin01"),
    (r"Baseball$|^Ball\d", "Baseball"),
    (r"BaseballGlove|^Glove", "BaseballGlove"),
    (r"Basketball", "BasketBall01"),
    (r"Teddy", "TeddyBear"),
    (r"Toy|Car\d", "ToyCar"),
    (r"Abraxo", "AbraxoCleaner"),
    (r"9Volt|NineVolt", "MakeshiftBattery01"),
    (r"Conductor|RelayCoil", "PowerRelayCoil"),
    (r"SensorModule", "SensorModule"),
    (r"VacuumTube", "VacuumTube"),
    (r"Cigarette(Pack|Carton)|CigPack", "CigaretteCarton"),
    (r"CigarBox|Cigar$", "CigarBox"),
    (r"^Cigarette\d", "Cigarette_Off01"),
    (r"Lighter", "Lighter"),
    (r"Pencil", "Pencil"),
    (r"Pen\d|^Pen$", "Pen01"),
    (r"PaintCan|Paint\d", "PaintCanEmpty"),
    (r"Paint ?brush", "Paintbrush_01"),
    (r"Scalpel|Razor", "SurgicalScalpel"),
    (r"Forceps|Twee[sz]ers", "Institute_Tweezers"),
    (r"Bonesaw", "Bonesaw"),
    (r"Scissors", "Scissors"),
    (r"Tubing|IVBag|BloodBag", "IVBag"),
    (r"Fuse", "Fuse"),
    (r"Comb\d|^Comb$|Hairbrush|Brush\d", "Hairbrush_01"),
    (r"Toothbrush", "Toothbrush"),
    (r"Soap", "Soap"),
    (r"Iron\d|ClothingIron|^Iron$", "ClothingIron"),
    (r"Cloth|Rag\d|^Rag|Towel", "DishRag01"),
    (r"^Basket|ShoppingBasket", "ShoppingBasket"),
    (r"PoolBall|BilliardBall|CueBall|Ball(One|Two|Three|Four|Five|Six|Seven|Eight|Nine)", "PoolBall01"),
    (r"PoolCue|BilliardCue|Cue\d", "PoolBallCue"),
    (r"Fertilizer|Dung", "Fertilizer"),
    (r"Pillow", "Pillow_01_Straw"),
    (r"Skull", "BonesSkull"),
    (r"Beaker|TestTube", "Beaker"),
    (r"Blowtorch", "Blowtorch"),
    (r"OilCan", "OilCan01"),
    (r"Coolant|AntiFreeze", "AntiFreeze"),
    (r"Yardstick|Ruler", "Yardstick"),
    (r"Magnifying", "MagnifyingGlass"),
    (r"Handcuff", "Handcuffs"),
    (r"Watch", "WatchSilver"),
    (r"Locket", "SilverLocket"),
    (r"Newspaper", "Newspaper"),
    (r"Chessboard|Chess", "Chessboard"),
    (r"BoardGame", "BoardGame01"),
    (r"Fire ?Extinguisher", "FireExtinguisher01"),
    (r"GasCan(ister)?", "GasCanister"),
    (r"Weight|Dumbbell|Barbell", "Weight01_10lb"),
    (r"Hubcap|HubCap", "AutomotiveHubCap01"),
    (r"Scale\d|KitchenScale", "KitchenScale"),
]
# New Vegas junk with no F4 twin (most are Fallout 3 / New Vegas crafting junk): F4 components picked by hand from
# what the thing is made of, after the twins F4 has for like objects (an F4 tool ~ 2 steel + 1 gears).
HAND = [
    (r"Gnome", [("c_Ceramic", 3)]),
    (r"Harmonica", [("c_Steel", 1), ("c_Wood", 1)]),
    (r"Crutch", [("c_Aluminum", 2), ("c_Rubber", 1)]),
    (r"Microphone", [("c_Steel", 2), ("c_Copper", 1), ("c_Circuitry", 1)]),
    (r"LawnmowerBlade", [("c_Steel", 3)]),
    (r"LeafBlower", [("c_Steel", 2), ("c_Plastic", 1), ("c_Gears", 1), ("c_Oil", 1)]),
    (r"VacuumCleaner", [("c_Steel", 2), ("c_Plastic", 2), ("c_Copper", 1), ("c_Gears", 1)]),
    (r"WoodChipper", [("c_Steel", 4), ("c_Gears", 2), ("c_Oil", 1)]),
    (r"FirehoseNozzle", [("c_Copper", 2), ("c_Steel", 1)]),
    (r"MotorcycleGasTank", [("c_Steel", 3), ("c_Oil", 1)]),
    (r"MotorcycleHandbrake", [("c_Steel", 1), ("c_Rubber", 1), ("c_Springs", 1)]),
    (r"SteamGaugeAssembly", [("c_Copper", 1), ("c_Glass", 1), ("c_Gears", 1), ("c_Springs", 1)]),
    (r"PilotLight", [("c_Copper", 1), ("c_Steel", 1)]),
    (r"Drained(MicrofusionCell|SmallEnergyCell|ElectronChargePack)", [("c_Copper", 1), ("c_Aluminum", 1)]),
    (r"DrainedFlamerFuelTank", [("c_Steel", 2)]),
    (r"BoxDetergent", [("c_Acid", 1), ("c_Cloth", 1)]),
    (r"WhetStone", [("c_Concrete", 1)]),
    (r"FakeGolfBall|FakePingPongBall", [("c_Plastic", 1)]),
    (r"SurgicalSyringe|JetEmpty", [("c_Plastic", 1), ("c_Glass", 1)]),
    (r"MedicalBrace", [("c_Steel", 1), ("c_Leather", 1), ("c_Screws", 1)]),
    (r"Opthalmoscope", [("c_Steel", 1), ("c_Glass", 1), ("c_Crystal", 1)]),
    (r"^AcousticGuitar", [("c_Wood", 3), ("c_Steel", 1)]),
    (r"^PaintGun", [("c_Steel", 1), ("c_Plastic", 1), ("c_Gears", 1)]),
    (r"WalkieTalkie", [("c_Plastic", 1), ("c_Circuitry", 1), ("c_Copper", 1)]),
    (r"Lunch ?box|LilScoutLunch", [("c_Steel", 2)]),
    (r"DLC03TeslaCoil", [("c_Copper", 3), ("c_Circuitry", 1)]),
    (r"DLC03SatelliteDish", [("c_Aluminum", 2), ("c_Circuitry", 1)]),
    (r"DLC03BrokenDetonator", [("c_Circuitry", 1), ("c_Plastic", 1)]),
    (r"DLC02CompassModule", [("c_Circuitry", 1), ("c_Crystal", 1)]),
    (r"BoardGame|DoorComponent", [("c_Steel", 2), ("c_Screws", 1)]),
]

# New Vegas items that are already the scrap the table gives (a fission battery, wonderglue, ...): never broken down.
COMPONENT_ITEMS = {"SpareParts", "WonderGlue", "ScrapElectronics", "DuctTape", "NukaColaBottle", "PlateDinnerCeramic",
                   "Turpentine", "FissionBattery", "Lead", "LeatherBelt", "Caps001", "SensorModule", "Conductor",
                   "VacuumTube", "ScrapMetal"}
DROP_WORDS = re.compile(r"(?i)^(nv|dlc0\d|empty|dirty|clean|broken|burned|burnt|old|new|small|large|big|full|clutter|"
                        r"junk|static|var|v|ms\d+|cg\d+|l\d+)$")


def words(edid):
    w = re.findall(r"[A-Z]?[a-z]+|[A-Z]+(?![a-z])", re.sub(r"\d+", " ", edid))
    return tuple(x.lower() for x in w if not DROP_WORDS.match(x))


def masters_of(path):
    """the number of masters a plugin names (TES4's MAST): the top byte of its own new records"""
    b = path.read_bytes()[:65536]
    return sum(1 for k, _ in esp.subrecords(b[24:24 + struct.unpack_from("<I", b, 4)[0]]) if k == "MAST")


def read_misc(path):
    b = path.read_bytes()
    out = []
    for h, d in esp.records(b, "MISC"):
        sd = dict(esp.subrecords(d))
        z = lambda k: nv_own.name(sd.get(k, b""))
        out.append((esp.form_id(h), z("EDID"), z("FULL"), z("MODL")))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--esm", default="nvws-data/esm")
    ap.add_argument("--data", default="nvws-data")
    # D9 (21 Dec): the load order the table is built in (one file a line, as clutterfile.py --files): a master's slot
    # is its place there, so the junk ids agree with clutter.txt's @file lines (MASTERS' order otherwise)
    ap.add_argument("--order")
    a = ap.parse_args()
    order = MASTERS
    if a.order:
        known = {m.lower(): m for m in MASTERS}  # (plugins.txt can have a name in another case)
        order = [known.get(n.lower()) for n in nv_own.order(a.order)]  # other files keep their slots, aren't read here
    D = Path(a.data)
    f4 = json.loads((D / "f4_misc_components.json").read_text())
    misc = {m["e"].lower(): m for m in f4["MISC"] if m.get("e")}
    misc_by_id = {m["id"]: m for m in f4["MISC"]}
    cmpo = f4["CMPO"]  # {id: {e, scrap}}
    by_model, by_words = {}, {}
    for m in f4["MISC"]:
        if not m.get("cvpa") or not m.get("e") or m["e"].startswith(("shipment_", "miscmod_")):
            continue
        mk = ntpath.basename(m.get("model", "")).lower()
        by_model[mk] = None if mk in by_model else m  # a model several F4 items share proves nothing
        by_words.setdefault(words(m["e"]), m)

    def parts(cvpa, depth=0):  # F4 (form id, count) -> {component EDID: count}
        tot = {}
        for cid, n in cvpa:
            if cid in cmpo:
                tot[cmpo[cid]["e"]] = tot.get(cmpo[cid]["e"], 0) + n
            elif cid in misc_by_id and depth < 3:  # a junk item as a component: its own components
                for k, v in parts(misc_by_id[cid].get("cvpa", []), depth + 1).items():
                    tot[k] = tot.get(k, 0) + v * n
            else:
                tot[cid] = tot.get(cid, 0) + n
        return tot

    nv_ids = {}
    for l in open(D / "nv_index.jsonl"):
        d = json.loads(l)
        if d.get("t") in ("MISC", "ALCH", "ARMO", "WEAP", "AMMO", "BOOK", "KEYM", "INGR"):
            nv_ids.setdefault(d["e"], d["id"])
    for e, (fid, _) in mod_items().items():
        nv_ids[e] = fid
    rules = list(RULES) + EXTRA

    def to_nv(comps):
        tot, free = {}, []
        for c, n in comps.items():
            b = c[:-6] if c.endswith("_scrap") else c
            for srcs, nv, div in rules:
                if b in srcs:
                    tot[(nv, div)] = tot.get((nv, div), 0) + n
                    break
            else:
                free.append(c)
        items = {}
        for (nv, div), t in tot.items():
            items[nv_ids[nv]] = items.get(nv_ids[nv], 0) + math.ceil(t / div)
        return items, free

    manual = [(re.compile(rx, re.I), misc.get(e.lower())) for rx, e in MANUAL]
    missing = [e for (rx, e), (_, m) in zip(MANUAL, manual) if m is None]
    hand = [(re.compile(rx, re.I), comps) for rx, comps in HAND]
    nv_all = [(slot, name, r) for slot, name in enumerate(order) if name and (Path(a.esm) / name).exists()
              for r in read_misc(Path(a.esm) / name)]
    nv_model_uses = {}
    for _, _, r in nv_all:
        k = ntpath.basename(r[3]).lower()
        nv_model_uses[k] = nv_model_uses.get(k, 0) + 1
    rows, clutter, counts = [], [], {}
    for slot, name in enumerate(order):
        p = Path(a.esm) / name if name else None
        if not p or not p.exists():
            continue
        own = masters_of(p)
        for fid, edid, full, model in read_misc(p):
            if fid >> 24 != own:  # an override of an earlier master's record
                continue
            fid &= 0xFFFFFF
            twin, how = None, "none"
            if edid in COMPONENT_ITEMS:
                how = "component"
            elif SKIP_EDID.match(edid) or SKIP_MODEL.search(model) or not full:
                how = "skip"
            elif edid.lower() in misc and misc[edid.lower()].get("cvpa"):
                twin, how = misc[edid.lower()], "edid"
            elif by_model.get(ntpath.basename(model).lower()) and nv_model_uses[ntpath.basename(model).lower()] <= 2:
                twin, how = by_model[ntpath.basename(model).lower()], "model"
            else:
                for rx, m in manual:
                    if m and rx.search(edid):
                        twin, how = m, "manual"
                        break
                else:
                    if words(edid) in by_words:
                        twin, how = by_words[words(edid)], "name"
            comps = parts(twin.get("cvpa", [])) if twin else {}
            if how == "none":
                for rx, hc in hand:
                    if rx.search(edid):
                        how, comps = "hand", dict(hc)
                        break
            counts[how] = counts.get(how, 0) + 1
            items, free = to_nv(comps)
            rows.append([name, "%06X" % fid, edid, full, how, twin["e"] if twin else "",
                         ", ".join("%s %d" % kv for kv in sorted(comps.items())),
                         " ".join("%s %d" % kv for kv in sorted(items.items())), ", ".join(sorted(free))])
            if items:
                base = "%02X%06X" % (slot, fid)
                clutter.append("@baseyield %s %s" % (base, " ".join("%s %d" % kv for kv in sorted(items.items()))))
                # (another language's letters stay as they are: which byte is a capital depends on the code page)
                clutter.append("@baselabel %s %s" % (base, (full.lower() if full.isascii() else full).replace("\t", " ")))
    head = ["file", "id", "edid", "name", "match", "f4_twin", "f4_components", "nv_yield", "no_nv_item"]
    (D / "nv_junk_components.tsv").write_text("\t".join(head) + "\n" + "\n".join("\t".join(r) for r in rows) + "\n",
                                              encoding="utf-8", errors="surrogateescape")
    (D / "nv_junk_clutter.txt").write_text(
        "# NV loose junk -> F4 twin components -> New Vegas items (tools/junk_table.py). Game-derived: never git.\n"
        "# base = runtime FormID (FalloutNV.esm 00, DLC masters 01.. in junk_table.MASTERS order)\n"
        + "\n".join(clutter) + "\n", encoding="cp1252", errors="surrogateescape")
    print("junk_table: %d MISC; %s; %d with a yield -> %s, %s" % (
        len(rows), ", ".join("%s %d" % kv for kv in sorted(counts.items())), len(clutter) // 2,
        D / "nv_junk_components.tsv", D / "nv_junk_clutter.txt"))
    if missing:
        print("MANUAL twins not in F4's MISC:", ", ".join(missing))


if __name__ == "__main__":
    main()
