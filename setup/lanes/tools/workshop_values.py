#!/usr/bin/env python3
"""workshop_values.py: phase 2's settlement numbers for every converted piece, read straight from Fallout4.esm (10 Dec 2026).
No lane: these are record data, not judgment. In: nvws-data/frames_pieces/pieces.tsv (the converter's manifest),
lanes10/f4_objects.jsonl (`esmdump.py Fallout4.esm objects STAT,FURN,...,AVIF`: PRPS actor-value properties and KWDA
keywords), f4_index.jsonl (EDIDs). Out: nvws-data/workshop_values.jsonl (game-derived, never git), one line per
piece: the ratings F4's WorkshopParentScript sums (food, water, safety, beds, power made and needed, happiness bonus, vendor
type and income), placement rules (dirt only, water allowed or required), and the work/guard/relaxation keywords that make
a piece something a settler is assigned to. F4's hard-coded actor values (form IDs below 0x800 have no AVIF record) are
named from what the pieces carry: 0x32E on generators only (3/5/10), 0x330 on powered things, 0x331 on crops (0.5/1),
0x332 on pumps and purifiers (3/10/40), 0x333 = AVIF `Safety` (guard posts 2, turrets/artillery), 0x334 on the 6 beds (1).
The rest (0x32F 500 on connectors and pylons: power reach; 0x336, 0x337, 0x339, 0x33D-0x33F, 0x34D) are kept raw."""
import json
import os
from pathlib import Path
D = Path(os.environ.get('NVWS_DATA', 'nvws-data'))  # D9: the first-run builder's work folder
HARD = {'0000032E': 'power_made', '0000032F': 'power_reach', '00000330': 'power_needed', '00000331': 'food', '00000332': 'water',
        '00000333': 'safety', '00000334': 'beds'}
NAMED = {'WorkshopRatingBonusHappiness': 'happiness_bonus', 'vendorIncome': 'vendor_income', 'Safety': 'safety'}
KW = ('WorkshopWorkObject', 'WorkshopGuardObject', 'WorkshopRelaxationObject', 'IsSleepFurniture', 'WorkshopCanBePowered',
      'WorkshopPowerConnection', 'WorkshopMustBeSnapped', 'UnscrappableObject', 'WorkshopContainerKeyword', 'Workbench_General',
      'WorkbenchCooking', 'WorkbenchChemlab', 'WorkshopStartPoweredOn', 'WorkshopStartUnpoweredOff')
f4 = {}
for l in open(D / 'f4_index.jsonl'):
    r = json.loads(l); f4[r['id']] = r['e']
objs = {}
for l in open(D / 'lanes10/f4_objects.jsonl'):
    r = json.loads(l); objs.setdefault(r['e'], r)
rows = [l.split('\t') for l in (D / 'frames_pieces/pieces.tsv').read_text().splitlines()]
cols = rows[0]; n = 0
with open(D / 'workshop_values.jsonl', 'w') as out:
    for row in rows[1:]:
        p = dict(zip(cols, row)); o = objs.get(p['f4edid'], {}); v = dict(fid=p['fid'], edid=p['edid'], f4edid=p['f4edid'], type=p['type'], recipe=p['recipe'])
        raw = {}
        for av, val in o.get('props', []):
            e = f4.get(av, '')
            if av in HARD: v[HARD[av]] = val
            elif e in NAMED: v[NAMED[e]] = val
            elif e.startswith('WorkshopRatingVendorType'): v['vendor_type'] = e[len('WorkshopRatingVendorType'):].lower()
            elif e.startswith('WorkshopRatingFoodType'): v['crop'] = e[len('WorkshopRatingFoodType'):].lower()
            elif e == 'WorkshopPlacementRestrictToDirtAV': v['dirt_only'] = True
            elif e == 'WorkshopPlacementRestrictToWaterAV': v['water_only'] = True
            elif e == 'WorkshopPlacementAllowWaterAV': v['water_ok'] = True
            elif e in ('WorkshopResourceObject',): v['resource_object'] = True
            else: raw[e or av] = val
        kws = [f4.get(k, k) for k in o.get('kw', [])]
        v['keywords'] = [k for k in kws if k in KW]
        if raw: v['raw'] = raw
        out.write(json.dumps(v) + '\n'); n += 1
print(n, 'pieces ->', D / 'workshop_values.jsonl')
