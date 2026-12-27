#!/usr/bin/env python3
"""pieces_extract.py OUT N (with f4conv's python and NIFTOOLS deps): N Fallout 4 workshop pieces -> OUT/<edid>.npz
(V, UV, tris, sid), OUT/<edid>_<k>.png (diffuse, 256 px), OUT/<edid>.json (model, textures, connect points).
Reads the player's own F4; the output stays on our machines (never git)."""
import json, random, struct, sys, tempfile, traceback, io
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "f4conv"))
import numpy as np
from PIL import Image
import esp, f4nif, dds, bgsm
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools'))
from nv_own import F4Data
from nifgen.formats.nif import NifFile
OUT, N = Path(sys.argv[1]), int(sys.argv[2]); OUT.mkdir(parents=True, exist_ok=True)
import os  # D9: the first-run builder gives the player's F4 Data (F4DATA) and its own work folder (NVWS_DATA)
F4D = os.environ.get('F4DATA', str(Path.home() / 'f4pa/game/Data')); IX = Path(os.environ.get('NVWS_DATA', '/dev/shm/nvws'))
F4 = F4Data(F4D); esm = (Path(F4D) / 'Fallout4.esm').read_bytes()
idx = {json.loads(l)['id']: json.loads(l) for l in open(IX / 'f4_index.jsonl')}
co = [json.loads(l) for l in open(IX / 'f4_cobj.jsonl')]
ws = [c for c in co if any(idx.get(k, {}).get('e', '').startswith('WorkshopRecipeFilter') for k in c['kw']) and idx.get(c['cnam'], {}).get('t') in ('STAT', 'FURN', 'SCOL', 'MSTT', 'ACTI', 'CONT', 'DOOR', 'LIGH')]
random.Random(3).shuffle(ws); done = 0
def cps(path):
    out = []
    d = NifFile.from_path(path)
    for b in d.blocks:
        if 'ConnectPoint' in type(b).__name__:
            for p in getattr(b, 'connect_points', None) or []:
                g = lambda k: getattr(p, k, None)
                vec = lambda v, ks: [float(getattr(v, k)) for k in ks] if v is not None and hasattr(v, ks[0]) else ([float(x) for x in v] if v is not None else None)
                out.append(dict(parent=f4nif._str(g('parent')), name=f4nif._str(g('name')), t=vec(g('translation'), 'xyz'), rot=vec(g('rotation'), 'wxyz'), scale=float(g('scale') or 1)))
    return out
for c in ws:
    if done >= N: break
    r = idx[c['cnam']]; e = r['e']
    try:
        h, data = esp.find_record(esm, r['t'], int(c['cnam'], 16))
        model = dict(esp.subrecords(data)).get('MODL', b'').rstrip(b'\0').decode('cp1252')
        if not model: continue
        nif = F4.read('Meshes\\' + model)
        with tempfile.TemporaryDirectory() as td:  # closed before it is read: Windows (D9)
            tp = Path(td) / 'piece.nif'; tp.write_bytes(nif); shapes, nodes = f4nif.read(str(tp)); cp = cps(str(tp))
        V, UV, T, S, tex = [], [], [], [], []
        off = 0
        for k, s in enumerate(shapes):
            if len(s.tris) == 0: continue
            dif = s.textures[0] if s.textures and s.textures[0] else ''
            if not dif and s.material and s.material.lower().endswith('.bgsm'):
                m = s.material if s.material.lower().startswith('materials') else 'Materials\\' + s.material
                try: dif = bgsm.read(F4.read(m))['textures']['diffuse']
                except Exception: dif = ''
            img = None
            if dif:
                try:
                    a = dds.load(F4.read(dif if dif.lower().startswith('textures') else 'Textures\\' + dif))
                    img = Image.fromarray(a).convert('RGB').resize((256, 256)); img.save(OUT / ('%s_%d.png' % (e, len(tex))))
                except Exception: img = None
            tex.append(dif if img else '')
            V.append(s.V); UV.append(s.UV); T.append(s.tris + off); S.append(np.full(len(s.tris), len(tex) - 1)); off += len(s.V)
        if not V or sum(len(t) for t in T) < 12: continue
        np.savez_compressed(OUT / (e + '.npz'), V=np.vstack(V).astype(np.float32), UV=np.vstack(UV).astype(np.float32), tris=np.vstack(T).astype(np.int32), sid=np.concatenate(S).astype(np.int16))
        (OUT / (e + '.json')).write_text(json.dumps(dict(edid=e, recipe=c['e'], type=r['t'], model=model, textures=tex, connect_points=cp)))
        done += 1; print(done, e, model, len(cp), 'cps', flush=True)
    except Exception as x:
        print('skip', e, repr(x)[:150], flush=True)
