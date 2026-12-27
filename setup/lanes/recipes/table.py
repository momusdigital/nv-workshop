"""The draft conversion table used by the recipe lanes (calibration, 9 Dec 2026; not the mod's final economy)."""
import math
NEW = {'NVWS_Wood': 'Wood Scrap', 'NVWS_Cloth': 'Cloth Scrap', 'NVWS_Plastic': 'Plastic Scrap'}   # items the mod adds
RULES = [  # (F4 components, New Vegas item EDID, divisor: count = ceil(total / divisor))
    (('c_Steel', 'c_Aluminum'), 'SpareParts', 2),
    (('c_Screws', 'c_Gears', 'c_Springs'), 'WonderGlue', 3),
    (('c_Copper', 'c_Circuitry', 'c_FiberOptics'), 'ScrapElectronics', 2),
    (('c_Rubber',), 'DuctTape', 3),
    (('c_Glass',), 'NukaColaBottle', 1),
    (('c_Ceramic',), 'PlateDinnerCeramic', 1),
    (('c_Oil',), 'Turpentine', 2),
    (('c_NuclearMaterial',), 'FissionBattery', 1),
    (('c_Wood',), 'NVWS_Wood', 1),
    (('c_Cloth',), 'NVWS_Cloth', 1),
    (('c_Plastic',), 'NVWS_Plastic', 1),
    (('Caps001',), 'Caps001', 1),
]
def base(c): return c[:-6] if c.endswith('_scrap') else c
def convert(comps):
    """comps: [(F4 EDID, count)] -> ({NV EDID: count}, [unmapped F4 EDIDs])"""
    tot, unm = {}, []
    for c, n in comps:
        b = base(c)
        for srcs, nv, div in RULES:
            if b in srcs: tot.setdefault((nv, div), 0); tot[(nv, div)] += n; break
        else: unm.append(c)
    return {nv: math.ceil(t / div) for (nv, div), t in tot.items()}, sorted(set(unm))
def table_text():
    lines = ['| Fallout 4 components (a `_scrap` form counts as its component) | New Vegas item (EDID) | Count |', '|---|---|---|']
    for srcs, nv, div in RULES:
        lines.append('| %s | %s%s | %s |' % (', '.join(srcs), nv, ' (new item: %s)' % NEW[nv] if nv in NEW else '', 'same total' if div == 1 else 'total of these components, divided by %d, rounded UP' % div))
    return '\n'.join(lines)
