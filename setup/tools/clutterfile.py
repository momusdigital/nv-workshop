#!/usr/bin/env python3
"""clutterfile.py [OUT]: write Data/NVWorkshop/clutter.txt for the plugin's settlements and clutter scrapping
(ws_settlements.inc, ws_clutter.inc), from the scrap surveys in nvws-data/. The output is
game-derived: copy it to the lab's Data/NVWorkshop/, never to git.

Settlements (SETTLEMENTS below): each has a map marker, an area (a circle round the marker and a height band), a
workbench spot and its references file (mojave_refs.jsonl from tools/settlement_scan.py: every reference in the
Mojave worldspace, as the labs' load order leaves it: FalloutNV.esm, the DLCs, YUP and the Unofficial Patch; the first
four used FalloutNV.esm alone until 10 Dec). Base classes: wolfhorn_scrap_classes.jsonl (the 76 bases near Wolfhorn Ranch, the
lanes' scrap survey, 9 Dec), settlements_scrap_classes.jsonl (the 64 further bases near the other settlements,
Claude's rulings by the same brief, 10 Dec) and settlements2_scrap_classes.jsonl (260 more for wave 5, by EDID rules,
SETTLEMENTS.md). Scrappable: the five classes below; natural rock, live plants and crops,
buildings, machines, markers and the rest ('other': doors, containers, creatures, items) are not, nor any persistent,
disabled, scripted or enable-parented reference, nor one that any script, condition or package names
(quest_targets.json from tools/settlement_scan.py): a quest may depend on it.

Loose junk (11 Dec): nv_junk_clutter.txt (tools/junk_table.py, the converter's table: every New Vegas MISC junk item
through its F4 twin, or picked by hand, to New Vegas items by the build costs' table) gives the yield and name of every
junk base TWINS below doesn't cover; TWINS wins where both have a base. Its bases are runtime ids in the labs' load order
(FalloutNV.esm 00, the DLC masters 01-09). JUNK_SKIP keeps out what New Vegas itself crafts or trades with.

Components: metal gives New Vegas's Scrap Metal; wood, cloth and concrete give the mod's own Wood Scrap, Cloth Scrap and
Concrete (MISC items in NVWorkshop.esp, tools/components_esp.py), named with load slot FE: the plugin turns FE into
the esp's slot, which differs between installs."""
import json, math, os, sys
from pathlib import Path

import nv_own

D = Path(os.environ.get('NVWS_DATA', 'nvws-data'))  # D9: the first-run builder's work folder
# (id, name, map marker, area (cx, cy, radius, zmin, zmax), workbench spot (x, y, yaw deg), references file). PHASE1.md
# "More settlements" says why each was chosen.
SETTLEMENTS = [
    ('wolfhorn', 'Wolfhorn Ranch', 0x0010C6C8, (-6816.0, -85920.0, 3000.0, 9000.0, 12500.0), (-6930.0, -85990.0, 0.0),
     'mojave_refs.jsonl'),
    ('drivein', 'California Sunset Drive-in', 0x000E3939, (-67587.0, -60038.0, 3000.0, 4900.0, 7300.0),
     (-67330.0, -60040.0, 270.0), 'mojave_refs.jsonl'),
    ('campground', 'Mountain Shadows Campground', 0x0010C6CB, (34720.0, 46920.0, 3000.0, 4300.0, 7400.0),
     (34950.0, 46920.0, 270.0), 'mojave_refs.jsonl'),
    ('farmstead', 'Raided Farmstead', 0x00154A65, (4824.0, -93416.0, 3000.0, 7400.0, 11500.0), (5050.0, -93416.0, 270.0),
     'mojave_refs.jsonl'),
    # wave 5 (10 Dec): eight more, chosen with tools/settlement_scan.py; SETTLEMENTS.md says why each. Their references come
    # from the scan's mojave_refs.jsonl. Areas: round the marker, smaller where a town or ruins is near (Poseidon, Mole
    # Rat Ranch); the height band spans the scrappable references and the marker, 800 below and 1,500 above. Bench: probed in
    # the game (ws_build_landslope at 24 points 450 and 650 units from the marker), the flattest (6 degrees at most) with
    # the most room from statics, facing the marker. 450+ units: a player arriving by fast travel is out of claiming
    # reach (250) until walking to the bench.
    ('horowitz', 'Horowitz Farmstead', 0x00155A58, (-46599.0, 127850.0, 3000.0, 3400.0, 6000.0), (-46599.0, 128300.0, 180.0),
     'mojave_refs.jsonl'),
    ('poseidon', 'Poseidon Gas Station', 0x00155A59, (-47856.0, 69344.0, 2500.0, 3400.0, 5800.0), (-47631.0, 68954.0, 330.0),
     'mojave_refs.jsonl'),
    ('moleratranch', 'Mole Rat Ranch', 0x0015A943, (4928.0, 111888.0, 2500.0, 3500.0, 6000.0), (4603.0, 112451.0, 150.0),
     'mojave_refs.jsonl'),
    ('junction15', 'Junction 15 Railway Station', 0x00156B16, (-15290.0, 30608.0, 3000.0, 3300.0, 6100.0),
     (-15853.0, 30933.0, 120.0), 'mojave_refs.jsonl'),
    ('mojavedrivein', 'Mojave Drive-in', 0x00159AC5, (-35507.0, -106311.0, 3000.0, 6000.0, 8900.0), (-35507.0, -105661.0, 180.0),
     'mojave_refs.jsonl'),
    ('railyard', 'Emergency Service Railyard', 0x000E393A, (-28859.0, -52039.0, 3000.0, 7100.0, 10300.0),
     (-29422.0, -51714.0, 120.0), 'mojave_refs.jsonl'),
    ('springmt', 'Spring Mt. Ranch State Park', 0x000CDF54, (-72696.0, 47052.0, 3000.0, 3300.0, 6100.0),
     (-73021.0, 47615.0, 150.0), 'mojave_refs.jsonl'),
    ('eastpump', 'East Pump Station', 0x000EEA83, (5683.0, 86937.0, 3000.0, 3400.0, 6900.0), (5120.0, 87262.0, 120.0),
     'mojave_refs.jsonl'),
]
ITEMS = {  # form id: name in the HUD message. FE...: the mod's own (NVWorkshop.esp, tools/components_esp.py; the plugin
    0x00031944: 'Scrap Metal',  # turns slot FE into the esp's)
    0xFE00F000: 'Wood Scrap',
    0xFE00F001: 'Cloth Scrap',
    0xFE00F002: 'Concrete',
}
# junk in nv_junk_clutter.txt that stays loot (EDID regex): empty Sarsaparilla bottles (two Nuka-Cola bottles for one
# bottle; ruled out in wave 6 with the other loose items New Vegas crafts with)
JUNK_SKIP = r'SSBottleEmpty\w*|\w*Sarsaparilla\w*Empty\w*'
CLASSES = {  # class: (label in the HUD, [(item, count)])
    'metal_debris': ('metal debris', [(0x00031944, 2)]),
    'dead_plant': ('dead plant', [(0xFE00F000, 1)]),
    'wood_debris': ('wood debris', [(0xFE00F000, 3)]),
    'concrete': ('concrete', [(0xFE00F002, 2)]),
    'cloth': ('sandbags and cloth', [(0xFE00F001, 2)]),
}
MULT = {  # big objects give more (EDID: multiplier)
    'ExteriorWaterTank01': 4, 'DLCPittScfBridge01': 3, 'DLCPittScfBridge03': 3, 'DLCPittScfBridge05': 3,
    'JunkWall01': 3, 'JunkWall02': 3, 'RCWaterCover': 2, 'RadioTower03Debris01': 2, 'RadioTower03Debris02': 2,
    'WoodShackPile01': 2, 'WoodShackPile02': 2, 'PowerStationBlock01': 2, 'MaizeWitheredBroken': 1,
    # the other settlements (10 Dec): car hulks and trailers, the playground, truss, big crates and tables
    'Car01HulkBodyStatic': 3, 'Car03HulkBodyStatic': 3, 'Car03A': 3, 'NVTruck': 4, 'Camper01': 4, 'Trusswork01': 2,
    'MerryGoRoundRuined01': 2, 'SwingsRuined01': 2, 'CrateLarge01': 2, 'ParkTable03': 2, 'ParkTable04': 2,
    'WoodShackPile01ALT': 2, 'WoodShackPile02ALT': 2,
    # wave 5: train cars, the patrol car, tanks, carts
    'BoxCar': 4, 'DLCPittBoxCar01': 4, 'NVNHPPatrolCarAltC': 3, 'HoldingTank02': 3, 'HoldingTank04': 3,
    'Motorcycle01Static': 2, 'SuperMutantCart': 2, 'DLCPittTruss01': 2, 'DLC01HandCar': 2,
}

# F4 twins (wave 6, 10 Dec): a New Vegas base whose EDID matches gets the class and HUD label here and the yield of its
# Fallout 4 twin. 'm:X' is F4's junk item X (its components, CVPA); 'r:X' is F4's workshop scrap recipe
# workshop_co_ScrapX (what scrapping X in a settlement gives). F4 components become New Vegas items by the recipe lanes'
# table (lanes/recipes/table.py RULES plus costs.py EXTRA: count = ceil(total / divisor)); F4 parts that are junk items
# themselves (Fuse, Lightbulb_Broken, the *_scrap items) count as their own components. Components with no New Vegas
# item (acid, asbestos, bone) give nothing. Not here: bottle caps and Sunset Sarsaparilla star caps (money, a quest),
# empty Sarsaparilla bottles, scrap metal, duct tape and other loose items New Vegas itself crafts with, markers
# (sit, sleep, wall), skeletons and skulls (bone: no item), buildings, roads and rock, and the conveyor belts (F4 keeps
# its factory machinery). Shrubs and withered crops keep their own small yield: F4's bush recipe (6 wood) is for a
# full bush, New Vegas's are tumbleweed-sized and number in the hundreds.
TWINS = [  # (EDID regex, class, label, F4 twin)
    # loose junk (MISC; the bucket is a movable static)
    (r'TinCan01', 'junk', 'tin can', 'm:TinCan01'),
    (r'TinCan02', 'junk', 'tin can', 'm:TinCan02'),
    (r'Plate04|DinnerPlate01', 'junk', 'tin plate', 'm:Plate_02_Dinner'),
    (r'CoffeeKettle', 'junk', 'kettle', 'm:PlayerHouse_TeaKettle01'),
    (r'PanCookingMetal', 'junk', 'frying pan', 'm:PlayerHouse_Ruin_PotsFryingPan01'),
    (r'Spatula01', 'junk', 'spatula', 'm:Spatula'),
    (r'BigPot', 'junk', 'cooking pot', 'm:CookingPot01'),
    (r'WhiskeyBottle01Empty01', 'junk', 'whiskey bottle', 'm:BottleEmptyWhiskey01'),
    (r'BurnedBook0\d', 'junk', 'burned book', 'r:Paper'),
    (r'Bucket01', 'junk', 'bucket', 'm:MetalBucket'),
    (r'StreetLitter0\d', 'junk', 'litter', 'r:Paper'),
    (r'Tire0\d', 'junk', 'tire', 'r:Tire'),
    # wrecks and big metal
    (r'Car0[13]HulkBodyStatic|Car03A|NVNHPPatrolCarAltC', 'wreck', 'car wreck', 'r:CarsRusty'),
    (r'NVTruck|Camper01', 'wreck', 'truck', 'r:Cars'),
    (r'Motorcycle01Static', 'wreck', 'motorcycle', 'r:Motorcycle01'),
    (r'BarrelToxicWaste01', 'wreck', 'toxic barrel', 'r:MetalBarrelRadioactive01'),
    (r'Barrel01|DLC03Barrel01', 'wreck', 'barrel', 'r:MetalBarrelRadioactive01'),
    (r'RefrigeratorBroken', 'wreck', 'refrigerator', 'r:Prewar_Refrigerator_Broken'),
    (r'MetalShelf0\d', 'wreck', 'metal shelf', 'r:OfficeFileCabinet'),
    (r'SignStop02|RRSign|NVSignHighway16003', 'wreck', 'sign', 'r:RoadSign'),
    (r'Barrier0[12]', 'wreck', 'barrier', 'r:ConstructionBarrier'),
    (r'CinderBlock01|CinderBlockStatic', 'wreck', 'cinder blocks', 'r:CinderBlock'),
    (r'CrateGenericNV|CrateLarge01', 'wreck', 'wooden crate', 'r:WoodCrates'),
    (r'NVGreyBirchDead0\d|NVSassafrasDead0\d', 'wreck', 'dead tree', 'r:TreeBlasted'),
    # towers (11 Dec playtest: Wolfhorn's lattice radio tower couldn't be scrapped; scrappable because the creator asked).
    # Not F4's: its scrap recipes' form lists (Fallout4.esm, read 11 Dec) name no tower, windmill or crane. The yields
    # borrow its biggest generic metal recipes (Metal08: 8 steel, Metal06: 6).
    (r'RadioTower03', 'structure', 'radio tower', 'r:Metal08'),
    (r'Windmill', 'structure', 'windmill', 'r:Metal06'),
    (r'CraneDest(Arm|Base)02|CraneStatic02', 'structure', 'crane', 'r:Metal08'),
    # what F4's form lists do name: collapsed houses (Houses: Res01ModernRubble*), guard rails (Metal06: GRail*), rubble
    # (CastleRubble), the utility sink; and a car the survey took for a building by its EDID
    (r'HouseRuined0[23]', 'structure', 'ruined house', 'r:Houses'),
    (r'WestSideBuildingTopDES\d\d|OTBldgDes(Corner05|Mid01)', 'structure', 'ruined wall', 'r:CastleRubble'),
    (r'SCOLGuardRail\w+', 'structure', 'guard rail', 'r:Metal06'),
    (r'Car03ChryslusBuildingStatic', 'wreck', 'car wreck', 'r:CarsRusty'),
    (r'DrinkSinkMetal00Rads', 'fixture', 'sink', 'r:UtilitySink'),
    (r'FireExtinguisher', 'junk', 'fire extinguisher', 'm:FireExtinguisher01'),
    (r'VLootArmorTier1LeatherArmor', 'container', 'armor case', 'r:MetalBox'),
    # furniture
    (r'BedMattress01Floor[LR]|SuperMutantBed[LR]', 'furniture', 'mattress', 'r:Mattress'),
    (r'BenchSuburban01', 'furniture', 'bench', 'r:LoungeChair'),
    # containers: what's inside goes to the workbench first (as F4)
    (r'MetalBox01Empty|MetalBox01Factory|FireHoseBox', 'container', 'metal box', 'r:MetalBox'),
    (r'SuitCase02|Briefcase01', 'container', 'suitcase', 'r:Loot_Prewar_Suitcase'),
    (r'GarbageCanUrban0\d', 'container', 'trash can', 'r:Metal04'),
    (r'Dumpster02', 'container', 'dumpster', 'r:Metal08'),
    (r'LootFirstAidKitNV', 'container', 'first aid box', 'r:Loot_Medkit'),
    (r'SSCrateContainer(Empty)?', 'container', 'crate', 'r:Loot_Woodcrate'),
    (r'ToolboxContainer|VLootToolsToolboxAbandonedLow|VLootStashToolboxAbandonedHi', 'container', 'toolbox',
     'r:Loot_Prewar_Toolbox'),
    (r'LootAmmoBox\w*|VLootAmmoTier1BoxBulletsMix', 'container', 'ammo box', 'r:Loot_AmmoBox'),
    (r'DresserAbandoned', 'container', 'dresser', 'r:PlayerHouse_Ruin_Dresser02_Empty'),
    (r'OvenRangeDirty01NoFood', 'container', 'stove', 'r:PlayerHouse_Ruin_Washer01'),
    (r'VLootRNDDuffleBag\w*|VLootFoodSackWastelandT2', 'container', 'bag', 'r:Loot_DuffleBag_Guns'),
    # lamps and machines
    (r'N?V?ParkingLotLight0\d', 'fixture', 'lamp post', 'r:StreetLamps'),
    (r'LLamp02|MetLight0\d|EmergencyLightOFF', 'fixture', 'lamp', 'r:Floorlamps'),
    (r'IndustrialMachine\d+(NoSound)?', 'fixture', 'machine', 'r:CartDiagnosticGarage'),
]
# bases the surveys left out that are the same kind of thing as ones they kept (EDID: class; 11 Dec coverage pass): a
# junk heap beside the other SuburbanRubblePiles, and the gate of the burnt picket fence
RECLASS = {'SuburbanRubblePile01bLiteLitter': 'concrete', 'NVFencePickBurntGate': 'wood_debris'}
TWIN_CLASSES = {'junk': 'junk', 'wreck': 'wreck', 'furniture': 'furniture', 'container': 'container', 'fixture': 'fixture',
                'structure': 'structure'}
# Why the rest of a settlement's references can't be scrapped (11 Dec): '@noscrap BASE CLASS' for every base with a
# reference in an area that isn't scrappable (its survey class, or 'unclassified'), '@keep REF REASON' for a reference of
# a scrappable base left out for its own sake. The plugin says why in the HUD and logs it when X or R finds nothing.
KEEP_ORDER = ('quest', 'persistent', 'script', 'owner', 'parent', 'disabled')
# References kept for what stands on them (20 Dec, review A2 and A8): a scrappable support under statics that can't fall
# (a Havok wake drops loose things, not statics), and the crane the Railyard's map marker 000E393A stands on (fast travel
# would land the player 700 up once it was gone)
KEEP_FIXED = {'000E277F': 'support', '000E278D': 'support',  # DLCPittTruss01: about 44 conveyor belts on them
              '000E277E': 'marker'}
# What goes with a reference when it is scrapped (20 Dec, review A9): Wolfhorn's water tank 001012FC takes its lid
# 001012FB (else it hangs in the air; its only collision is the transparent layer), its valve 00101319 and its sound
# 00171238 (EMTWaterTankSmall)
WITH = {'001012FC': ['001012FB', '00101319', '00171238']}


def twin_yields():
    """{twin: ({NV item id: count}, [F4 parts with no New Vegas item])} for every twin TWINS names; the item names"""
    import re  # noqa: F401
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from costs import EXTRA, RULES  # the F4 component -> New Vegas item table build costs use
    from components_esp import by_edid as mod_items
    f4 = json.loads((D / 'f4_misc_components.json').read_text())  # F4 MISC and CMPO records (Fallout4.esm)
    misc = {m['e']: m for m in f4['MISC'] if 'e' in m}
    misc_by_id = {m['id']: m for m in f4['MISC']}
    cmpo = {k: v.get('e', k) for k, v in f4['CMPO'].items()}
    recipes = {}
    for l in open(D / 'f4_cobj.jsonl'):
        r = json.loads(l)
        if r['e'].startswith('workshop_co_Scrap'):
            recipes[r['e'][len('workshop_co_Scrap'):]] = r.get('comps', [])
    nv = {}
    for l in open(D / 'nv_index.jsonl'):
        d = json.loads(l)
        if d.get('t') == 'MISC':
            nv.setdefault(d['e'], (int(d['id'], 16), d.get('n') or d['e']))
    for e, (fid, name) in mod_items().items():
        nv[e] = (int(fid, 16), name)
    rules = list(RULES) + list(EXTRA)

    def parts(comps, depth=0):  # F4 (form id, count) -> {component EDID: count}
        out = {}
        for cid, k in comps:
            if cid in cmpo:
                out[cmpo[cid]] = out.get(cmpo[cid], 0) + k
            elif cid in misc_by_id and 'cvpa' in misc_by_id[cid] and depth < 3:
                for c, m in parts(misc_by_id[cid]['cvpa'], depth + 1).items():
                    out[c] = out.get(c, 0) + m * k
        return out

    res = {}
    for _, _, _, tw in TWINS:
        if tw in res:
            continue
        kind, name = tw.split(':', 1)
        comps = misc[name]['cvpa'] if kind == 'm' else recipes[name]
        tot, free = {}, []
        for c, k in parts(comps).items():
            for srcs, item, div in rules:
                if c in srcs:
                    tot[(item, div)] = tot.get((item, div), 0) + k
                    break
            else:
                free.append(c)
        items = {}
        for (item, div), t in tot.items():
            fid = nv[item][0]
            items[fid] = items.get(fid, 0) + math.ceil(t / div)
        res[tw] = (items, free)
    names = {fid: name for fid, name in nv.values()}
    return res, names


def junk_table():
    """nv_junk_clutter.txt (the converter's loose-junk table): {base: ({item: count}, label)}, without JUNK_SKIP"""
    import re
    f = D / 'nv_junk_clutter.txt'
    if not f.exists():
        return {}, {}
    names, ys, labels = {}, {}, {}
    for l in open(D / 'nv_index.jsonl'):
        r = json.loads(l)
        names[int(r['id'], 16)] = (r.get('e') or '', r.get('n') or '')
    for l in open(f, encoding='cp1252', errors='surrogateescape'):
        t = l.split()
        if l.startswith('@baseyield'):
            ys[int(t[1], 16)] = {int(t[i], 16): int(t[i + 1]) for i in range(2, len(t) - 1, 2)}
        elif l.startswith('@baselabel'):
            labels[int(t[1], 16)] = l.split(None, 2)[2].strip()
    out = {b: (its, labels.get(b, 'junk')) for b, its in ys.items()
           if its and not re.fullmatch(JUNK_SKIP, names.get(b, ('', ''))[0])}
    return out, {i: n for i, (_, n) in names.items() if n}


# the labs' load order (a lab's plugins.txt, 20 Dec), the order mojave_refs.jsonl and nv_index.jsonl were made in
FILES = ['FalloutNV.esm', 'DeadMoney.esm', 'HonestHearts.esm', 'OldWorldBlues.esm', 'LonesomeRoad.esm',
         'GunRunnersArsenal.esm', 'ClassicPack.esm', 'MercenaryPack.esm', 'TribalPack.esm', 'CaravanPack.esm',
         'YUP - Base Game + All DLC.esm', 'Unofficial Patch NVSE Plus.esp']


def load_order():
    """--files ORDER_TXT (build.py's, one file a line) or FILES"""
    if '--files' in sys.argv:
        i = sys.argv.index('--files')
        p = sys.argv[i + 1]
        del sys.argv[i:i + 2]
        return nv_own.order(p)
    return FILES


# The settlements whose people can throw the player out (plugin/ws_unhappy_map.h: warned at happiness 15, lost at 10).
# Fallout 4 sets it (AllowUnownedFromLowHappiness) on 12 of its 30 workshops; every New Vegas one starts empty, so: none.
CAN_LOSE = set()


def main():
    cls = {}
    edid = {}
    for f in ('wolfhorn_scrap_classes.jsonl', 'settlements_scrap_classes.jsonl', 'settlements2_scrap_classes.jsonl'):
        for l in open(D / f):
            r = json.loads(l)
            cls[int(r['base'], 16)] = r['cls']
            edid[int(r['base'], 16)] = r['edid']
    out = ['# NVWorkshop settlements and their scrappable New Vegas references (tools/clutterfile.py). Game-derived: never git.',
           '# Lines: @item id name | @label class text | @yield class item count ... | @mult base n |',
           '# @baseyield base item count ... | @baselabel base text (an F4 twin: wins over the class) |',
           '# @settlement id marker name | @area cx cy radius zmin zmax | @bench x y yaw | <ref> <base> <class> <x> <y> <z> |',
           '# @noscrap base class (in an area, not scrappable) | @keep ref reason (a scrappable base\'s reference left out)',
           '# @with ref ref... (scrapped with the first) | @file slot name (D9: the file each id\'s slot names here)']
    # D9 (20 Dec): the files behind the ids' slots, in the load order mojave_refs.jsonl was scanned with (settlement_scan.py),
    # so the plugin maps each id to the slot its file has in the player's game and drops rows of a file it doesn't load
    # (a DLC or patch the player lacks): FILES, or --files a plugins.txt in that order
    out += ['@file %02X %s' % (i, n) for i, n in enumerate(load_order())]
    # F4 twins: every base in the Mojave whose EDID a TWINS rule matches
    import re
    tw, names = twin_yields()
    base_edid = {}
    for l in open(D / 'mojave_refs.jsonl'):
        r = json.loads(l)
        if r.get('edid'):
            base_edid[int(r['base'], 16)] = r['edid']
    twin_of = {}  # base -> (class, label, twin)
    for b, e in base_edid.items():
        if e in RECLASS:
            cls[b], edid[b] = RECLASS[e], e
        for rx, c, label, t in TWINS:
            if re.fullmatch(rx, e):
                twin_of[b] = (c, label, t)
                cls[b] = c
                edid[b] = e
                break
    junk, nv_names = junk_table()
    junk = {b: v for b, v in junk.items() if b not in twin_of}  # TWINS wins
    for b in junk:
        cls[b] = 'junk'
    items = dict(ITEMS)
    for t, (its, _) in tw.items():
        for fid in its:
            items.setdefault(fid, names.get(fid, '%08X' % fid))
    for its, _ in junk.values():
        for fid in its:
            items.setdefault(fid, names.get(fid) or nv_names.get(fid, '%08X' % fid))
    out += ['@item %08X %s' % (i, n) for i, n in items.items()]
    for c, (label, ys) in CLASSES.items():
        out.append('@label %s %s' % (c, label))
        out.append('@yield %s %s' % (c, ' '.join('%08X %d' % y for y in ys)))
    for c in TWIN_CLASSES:
        out.append('@label %s %s' % (c, c))
    for b, e in sorted(edid.items()):
        if e in MULT and cls[b] in CLASSES and b not in twin_of:
            out.append('@mult %08X %d' % (b, MULT[e]))
    for b, (c, label, t) in sorted(twin_of.items()):
        its, free = tw[t]
        if its:
            out.append('@baseyield %08X %s' % (b, ' '.join('%08X %d' % kv for kv in sorted(its.items()))))
            out.append('@baselabel %08X %s' % (b, label))
            out.append('# %s: %s, F4 %s%s' % (base_edid[b], c, t,
                                             ' (nothing for %s)' % ', '.join(free) if free else ''))
    for b, (its, label) in sorted(junk.items()):
        out.append('@baseyield %08X %s' % (b, ' '.join('%08X %d' % kv for kv in sorted(its.items()))))
        out.append('@baselabel %08X %s' % (b, label))
    print('loose junk from nv_junk_clutter.txt: %d bases (beyond the %d F4-twin bases)' % (len(junk), len(twin_of)),
          file=sys.stderr)
    seen = set()
    # every reference a script, condition, package, enable parent or linked ref names (tools/settlement_scan.py): never
    # scrappable, even when not persistent
    qt = set(json.loads((D / 'quest_targets.json').read_text())) if (D / 'quest_targets.json').exists() else set()
    skipped_qt = 0
    noscrap, keep = {}, {}
    for sid, name, marker, area, bench, refs in SETTLEMENTS:
        out.append('@settlement %s %08X %s' % (sid, marker, name))
        out.append('@area %.0f %.0f %.0f %.0f %.0f' % area)
        out.append('@bench %.0f %.0f %.0f' % bench)
        if sid in CAN_LOSE:
            out.append('@canlose')
        n = {}
        for l in open(D / refs):
            r = json.loads(l)
            b = int(r['base'], 16)
            c = cls.get(b)
            x, y, z = r['pos']
            if r['id'] in seen or math.hypot(x - area[0], y - area[1]) > area[2] or not area[3] <= z <= area[4]:
                continue
            if c not in CLASSES and not (b in twin_of and tw[twin_of[b][2]][0]) and b not in junk:
                noscrap.setdefault(b, c or 'unclassified')
                continue
            if r['id'] in KEEP_FIXED:
                keep[r['id']] = KEEP_FIXED[r['id']]
                continue
            why = [w for w, on in (('quest', r['id'] in qt), ('persistent', r['persistent']), ('script', r['script']),
                                   ('owner', r.get('owner')), ('parent', r['enable_parent']), ('disabled', r['disabled']))
                   if on]
            if why:
                keep[r['id']] = why[0]
                skipped_qt += r['id'] in qt
                continue
            seen.add(r['id'])
            out.append('%s %08X %s %.1f %.1f %.1f' % (r['id'], b, c, x, y, z))
            n[c] = n.get(c, 0) + 1
        print('%s: %d references: %s' % (name, sum(n.values()), ', '.join('%s %d' % kv for kv in sorted(n.items()))),
              file=sys.stderr)
    out += ['@noscrap %08X %s' % kv for kv in sorted(noscrap.items())]
    out += ['@keep %s %s' % kv for kv in sorted(keep.items())]
    out += ['@with %s %s' % (k, ' '.join(v)) for k, v in sorted(WITH.items())]
    print('quest-targeted references skipped: %d; %d bases not scrappable, %d references kept' %
          (skipped_qt, len(noscrap), len(keep)), file=sys.stderr)
    text = '\n'.join(out) + '\n'
    if len(sys.argv) > 1:  # a file's name in the PC's own code page, as the game holds it
        Path(sys.argv[1]).write_bytes(b''.join((nv_own.to_ansi(l) if l.startswith('@file ') else nv_own.name_bytes(l)) + b'\n' for l in out))
    else:
        sys.stdout.write(text)


if __name__ == '__main__':
    main()
