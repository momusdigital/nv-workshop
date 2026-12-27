#!/usr/bin/env python3
"""pieces_index.py OUT (with f4conv's python and NIFTOOLS deps): every Fallout 4 workshop piece -> OUT/<edid>.json
(edid, recipe, type, model, connect points, variant_of). Unlike pieces_extract.py (a sample with renders), it takes every
workshop recipe of our build menu (build_menu.jsonl) and expands the 151 that make a form list (F4 picks one member at random: the shack walls' variants), so
each member model is converted once. Base game only (Fallout4.esm). Output stays on our machines (never git)."""
import json, sys, tempfile, zlib
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import tempfile  # noqa: E402
sys.argv, OUT = [sys.argv[0], str(Path(tempfile.gettempdir()) / 'nvws_px_unused'), '0'], Path(sys.argv[1])  # pieces_extract's own argv: no sample run
import pieces_extract as px  # noqa: E402  (its loop is skipped with N = 0)
from esp import find_record, subrecords  # noqa: E402

OUT.mkdir(parents=True, exist_ok=True)
TYPES = ('STAT', 'FURN', 'SCOL', 'MSTT', 'ACTI', 'CONT', 'DOOR', 'LIGH', 'FLOR', 'TERM')


def members(fid, seen):
    r = px.idx.get('%08X' % fid)
    if not r or fid in seen:
        return []
    seen.add(fid)
    if r['t'] != 'FLST':
        return [fid] if r['t'] in TYPES else []
    h, data = find_record(px.esm, 'FLST', fid)
    out = []
    for k, v in subrecords(data):
        if k == 'LNAM':
            out += members(int.from_bytes(v[:4], 'little'), seen)
    return out


done = skipped = 0
have = set()
menu = {json.loads(l)['recipe'] for l in open(px.IX / 'build_menu.jsonl', encoding='utf-8')}  # our ruling: the other recipes' pieces stay out
models = {}  # form id -> model, of every record of TYPES (Fallout4.esm has two groups of some, so not esp.records)
at, end = 24 + int.from_bytes(px.esm[4:8], 'little'), len(px.esm)
while at < end:
    t, n = px.esm[at:at + 4], int.from_bytes(px.esm[at + 4:at + 8], 'little')
    if t == b'GRUP':
        at += 24 if px.esm[at + 12:at + 16] != b'\0\0\0\0' or px.esm[at + 8:at + 12].decode('latin1') in TYPES else n
        continue
    if t.decode('latin1') in TYPES:
        d = px.esm[at + 24:at + 24 + n]
        d = zlib.decompress(d[4:]) if px.esm[at + 10] & 4 else d
        models[int.from_bytes(px.esm[at + 12:at + 16], 'little')] = dict(subrecords(d)).get('MODL', b'').rstrip(b'\0').decode('cp1252', 'replace')
    at += 24 + n


for c in px.co:
    if not any(px.idx.get(k, {}).get('e', '').startswith('WorkshopRecipeFilter') for k in c['kw']):
        continue
    top = px.idx.get(c['cnam'])
    if not top:
        continue
    fids = members(int(c['cnam'], 16), set())
    for fid in fids:
        r = px.idx['%08X' % fid]
        e = r['e']
        if e in have:
            continue
        try:
            model = models.get(fid, '')
            if not model:
                skipped += 1
                continue
            if c['e'] not in menu:
                if px.F4.has('Meshes\\' + model):  # a piece belongs to the first recipe that makes it
                    have.add(e)
                continue
            nif = px.F4.read('Meshes\\' + model)
            # a closed file, read by name: Windows can't open a NamedTemporaryFile a second time while it is open (D9)
            with tempfile.TemporaryDirectory() as td:
                tp = Path(td) / 'piece.nif'
                tp.write_bytes(nif)
                cp = px.cps(str(tp))
            (OUT / (e + '.json')).write_text(json.dumps(dict(edid=e, recipe=c['e'], type=r['t'], model=model, connect_points=cp,
                                                             variant_of=top['e'] if top['t'] == 'FLST' else '')))
            have.add(e)
            done += 1
        except Exception as x:
            skipped += 1
            print('skip', e, repr(x)[:150], flush=True)
print(done, 'pieces,', skipped, 'skipped')
