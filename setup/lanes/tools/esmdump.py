#!/usr/bin/env python3
"""esmdump.py ESM CMD [ARG]: what the lane calibration sets need from a game master (stdlib only; output JSON lines, kept off git).
  index            every record: form id, type, EDID, FULL (zstring masters only), value/weight for MISC
  dfob / flst      F4 default objects (EDID, form) / form lists (EDID, entries)
  cobj             F4 constructible objects: EDID, created object, components (FVPA), keywords (FNAM), workbench (BNAM)
  cell REGEX       references in cells whose EDID matches: base form, position, flags, persistent or not
"""
import json, re, struct, sys, zlib
COMP = 0x40000
def subs(d):
    o, out, big = 0, [], None
    while o + 6 <= len(d):
        t = d[o:o + 4].decode('latin1'); n = struct.unpack_from('<H', d, o + 4)[0]
        if t == 'XXXX': big = struct.unpack_from('<I', d, o + 6)[0]; o += 6 + n; continue
        if big is not None: n, big = big, None
        out.append((t, d[o + 6:o + 6 + n])); o += 6 + n
    return out
def walk(b, o, end, ctx):
    while o < end:
        t = b[o:o + 4]; size = struct.unpack_from('<I', b, o + 4)[0]
        if t == b'GRUP':
            label = b[o + 8:o + 12]; gt = struct.unpack_from('<i', b, o + 12)[0]
            yield from walk(b, o + 24, o + size, ctx + [(gt, label)]); o += size; continue
        flags, fid = struct.unpack_from('<II', b, o + 8)
        d = b[o + 24:o + 24 + size]
        if flags & COMP:
            try: d = zlib.decompress(d[4:])
            except zlib.error: d = b''
        yield t.decode('latin1'), fid, flags, d, ctx
        o += 24 + size
def edid(s): return dict(s).get('EDID', b'').rstrip(b'\0').decode('cp1252', 'replace')
def main():
    path, cmd = sys.argv[1], sys.argv[2]; b = open(path, 'rb').read()
    n = struct.unpack_from('<I', b, 4)[0]; start = 24 + n
    if cmd == 'index':
        lstr = bool(struct.unpack_from('<I', b, 8)[0] & 0x80)  # Fallout 4's master: a FULL is a string's number
        for t, fid, fl, d, ctx in walk(b, start, len(b), []):
            if t in ('REFR', 'ACHR', 'ACRE', 'PGRE', 'NAVM', 'LAND', 'INFO', 'PMIS'): continue
            s = subs(d); r = dict(id='%08X' % fid, t=t, e=edid(s))
            full = dict(s).get('FULL')
            if full and not lstr:
                r['n'] = full.rstrip(b'\0').decode('cp1252', 'surrogateescape')  # (every byte kept: nv_own.name)
            if t == 'MISC' and 'DATA' in dict(s) and len(dict(s)['DATA']) >= 8:
                r['val'], r['wt'] = struct.unpack_from('<if', dict(s)['DATA'])
            print(json.dumps(r))
    elif cmd == 'cobj':
        for t, fid, fl, d, ctx in walk(b, start, len(b), []):
            if t != 'COBJ': continue
            s = subs(d); m = dict(s)
            fv = m.get('FVPA', b''); comps = [('%08X' % struct.unpack_from('<I', fv, i)[0], struct.unpack_from('<I', fv, i + 4)[0]) for i in range(0, len(fv) - 7, 8)]
            kw = m.get('FNAM', b''); kws = ['%08X' % struct.unpack_from('<I', kw, i)[0] for i in range(0, len(kw) - 3, 4)]
            print(json.dumps(dict(id='%08X' % fid, e=edid(s), cnam='%08X' % struct.unpack_from('<I', m['CNAM'])[0] if 'CNAM' in m else None,
                                  bnam='%08X' % struct.unpack_from('<I', m['BNAM'])[0] if 'BNAM' in m else None, comps=comps, kw=kws)))
    elif cmd == 'cell':
        rx = re.compile(sys.argv[3], re.I); cur = None
        for t, fid, fl, d, ctx in walk(b, start, len(b), []):
            if t == 'CELL':
                s = subs(d); e = edid(s); cur = ('%08X' % fid, e) if rx.search(e) else None
                if cur: print(json.dumps(dict(cell=cur[0], e=e, full=dict(s).get('FULL', b'').rstrip(b'\0').decode('cp1252', 'replace'))))
                continue
            if t in ('REFR', 'ACHR', 'ACRE') and cur and ctx and struct.unpack_from('<I', ctx[-1][1])[0] == int(cur[0], 16) or (t in ('REFR', 'ACHR', 'ACRE') and cur and len(ctx) >= 1 and ctx[-1][0] in (8, 9, 10) and struct.unpack_from('<I', ctx[-1][1])[0] == int(cur[0], 16)):
                s = subs(d); m = dict(s)
                pos = struct.unpack_from('<6f', m['DATA']) if len(m.get('DATA', b'')) >= 24 else None
                print(json.dumps(dict(cell=cur[0], id='%08X' % fid, t=t, e=edid(s), base='%08X' % struct.unpack_from('<I', m['NAME'])[0] if 'NAME' in m else None,
                                      pos=[round(x, 1) for x in pos[:3]] if pos else None, persistent=bool(fl & 0x400), disabled=bool(fl & 0x800),
                                      door=('XTEL' in m), scale=struct.unpack_from('<f', m['XSCL'])[0] if 'XSCL' in m else 1.0, sub=sorted(set(m) - {'EDID', 'NAME', 'DATA'}))))
def near(b, start, x, y, r):
    for t, fid, fl, d, ctx in walk(b, start, len(b), []):
        if t not in ('REFR', 'ACHR', 'ACRE'): continue
        m = dict(subs(d))
        if len(m.get('DATA', b'')) < 24: continue
        p = struct.unpack_from('<6f', m['DATA'])
        if (p[0] - x) ** 2 + (p[1] - y) ** 2 > r * r: continue
        print(json.dumps(dict(id='%08X' % fid, t=t, base='%08X' % struct.unpack_from('<I', m['NAME'])[0] if 'NAME' in m else None,
                              pos=[round(v, 1) for v in p[:3]], rotz=round(p[5], 3), persistent=bool(fl & 0x400), disabled=bool(fl & 0x800), door='XTEL' in m,
                              marker='XMRK' in m, mname=m.get('FULL', b'').rstrip(b'\0').decode('cp1252', 'replace') if 'XMRK' in m else None,
                              scale=round(struct.unpack_from('<f', m['XSCL'])[0], 2) if 'XSCL' in m else 1.0, owner='XOWN' in m, linked='XLKR' in m, script='XSCR' in m or 'SCRO' in m,
                              enable_parent='XESP' in m)))
if sys.argv[2] == 'markers':
    b = open(sys.argv[1], 'rb').read(); n = struct.unpack_from('<I', b, 4)[0]
    for t, fid, fl, d, ctx in walk(b, 24 + n, len(b), []):
        if t == 'REFR':
            m = dict(subs(d))
            if 'XMRK' in m and re.search(sys.argv[3], m.get('FULL', b'').decode('cp1252', 'replace'), re.I):
                print(json.dumps(dict(id='%08X' % fid, name=m['FULL'].rstrip(b'\0').decode('cp1252'), pos=struct.unpack_from('<3f', m['DATA']))))
elif sys.argv[2] == 'objects':
    # objects TYPES (comma list): base objects with model, bounds (OBND), FULL (zstring masters), keywords (KWDA) and F4 actor
    # value properties (PRPS: workshop ratings like food, water, defense); added 10 Dec for the build-menu and ratings lanes
    b = open(sys.argv[1], 'rb').read(); n = struct.unpack_from('<I', b, 4)[0]; want = set(sys.argv[3].split(','))
    for t, fid, fl, d, ctx in walk(b, 24 + n, len(b), []):
        if t not in want: continue
        s = subs(d); m = dict(s); r = dict(id='%08X' % fid, t=t, e=edid(s))
        if 'MODL' in m: r['model'] = m['MODL'].rstrip(b'\0').decode('cp1252', 'replace')
        if len(m.get('OBND', b'')) >= 12: r['bounds'] = list(struct.unpack_from('<6h', m['OBND']))
        full = m.get('FULL')
        if full and len(full) != 4: r['n'] = full.rstrip(b'\0').decode('cp1252', 'replace')
        if 'KWDA' in m: r['kw'] = ['%08X' % struct.unpack_from('<I', m['KWDA'], i)[0] for i in range(0, len(m['KWDA']) - 3, 4)]
        if 'PRPS' in m: r['props'] = [['%08X' % struct.unpack_from('<I', m['PRPS'], i)[0], round(struct.unpack_from('<f', m['PRPS'], i + 4)[0], 3)] for i in range(0, len(m['PRPS']) - 7, 8)]
        if 'SCRI' in m: r['script'] = '%08X' % struct.unpack_from('<I', m['SCRI'])[0]
        if 'VMAD' in m: r['vmad'] = sorted(set(re.findall(rb'[A-Za-z_][A-Za-z0-9_:]{5,}Script', m['VMAD'])))[:6]
        if r.get('vmad'): r['vmad'] = [x.decode() for x in r['vmad']]
        if t == 'NPC_':  # 10 Dec, settler bases: ACBS flags (0x1 female, 0x2 essential), race, class, voice, template, factions
            if len(m.get('ACBS', b'')) >= 4: r['flags'] = struct.unpack_from('<I', m['ACBS'])[0]
            for k, f in (('RNAM', 'race'), ('CNAM', 'class'), ('VTCK', 'voice'), ('TPLT', 'template')):
                if len(m.get(k, b'')) >= 4: r[f] = '%08X' % struct.unpack_from('<I', m[k])[0]
            r['factions'] = ['%08X' % struct.unpack_from('<I', v)[0] for k, v in s if k == 'SNAM' and len(v) >= 4]
            r['items'] = len([1 for k, v in s if k == 'CNTO'])
        print(json.dumps(r))
elif sys.argv[2] in ('dfob', 'flst'):
    # dfob: default objects (DFOB: EDID, the form in DATA); flst: form lists (FLST: EDID, LNAM entries). 12 Dec, for
    # Workshop::HandleUnsupportedItem's recipe maps (gen_snapprops.py)
    b = open(sys.argv[1], 'rb').read(); n = struct.unpack_from('<I', b, 4)[0]; want = sys.argv[2].upper()
    for t, fid, fl, d, ctx in walk(b, 24 + n, len(b), []):
        if t != want: continue
        s = subs(d); m = dict(s); r = dict(id='%08X' % fid, e=edid(s))
        if t == 'DFOB' and len(m.get('DATA', b'')) >= 4: r['form'] = '%08X' % struct.unpack_from('<I', m['DATA'])[0]
        if t == 'FLST': r['forms'] = ['%08X' % struct.unpack_from('<I', v)[0] for k, v in s if k == 'LNAM' and len(v) >= 4]
        print(json.dumps(r))
elif sys.argv[2] == 'near':
    b = open(sys.argv[1], 'rb').read(); n = struct.unpack_from('<I', b, 4)[0]
    near(b, 24 + n, float(sys.argv[3]), float(sys.argv[4]), float(sys.argv[5]))
elif sys.argv[2] == 'values':
    # values: each recipe ingredient's value as TESValueForm::GetFormValue (0x140169b10) reads it (12 Dec, the building
    # XP of RewardWorkshopExperience): CMPO, MISC and AMMO DATA's first int32, ALCH ENIT's first int32 (an alchemy item is a
    # magic item: GetFormValue takes MagicItem::GetCost there; APPROX: the record's value)
    b = open(sys.argv[1], 'rb').read(); n = struct.unpack_from('<I', b, 4)[0]
    for t, fid, fl, d, ctx in walk(b, 24 + n, len(b), []):
        if t not in ('CMPO', 'MISC', 'AMMO', 'ALCH', 'INGR'): continue
        s = subs(d); m = dict(s); k = 'ENIT' if t in ('ALCH', 'INGR') else 'DATA'
        if len(m.get(k, b'')) >= 4:
            print(json.dumps(dict(id='%08X' % fid, t=t, e=edid(s), val=struct.unpack_from('<i', m[k])[0])))
else:
    main()
