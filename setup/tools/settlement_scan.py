#!/usr/bin/env python3
"""settlement_scan.py [--out DIR] MASTER [PLUGIN ...]: everything choosing settlements needs from the game's masters, on
the Mac (stdlib only). Give the files in the labs' load order (FalloutNV.esm, the DLCs, YUP, the Unofficial Patch): a
later file's record of a reference replaces the earlier one (YUP moves and fixes vanilla references), and form ids are
mapped through each file's masters to load-order ids. Output is game-derived, so it goes to DIR (default
nvws-data), never to git:

  mojave_refs.jsonl     every reference in the Mojave worldspace (WastelandNV): id, kind (REFR/ACHR/ACRE), base, base's
                        record type and EDID, position, and the flags a quest could hang on: persistent, initially
                        disabled, door (XTEL), owned (XOWN), scripted (XSCR/SCRO), enable parent (XESP), linked (XLKR),
                        map marker (XMRK: name and type)
  quest_targets.json    every form id any record points at from a place that names a specific reference: compiled
                        script references (SCRO, in scripts, quests, dialogue, packages), condition parameters and
                        run-on references (CTDA), package locations and targets (PLDT, PTDT), enable parents (XESP) and
                        linked refs (XLKR). A scrappable reference must not be in it.
  markers.jsonl         every Mojave map marker with counts within 3,000 units: actors (named and not), doors, owned,
                        scripted, enable-parented and quest-targeted references, containers, statics, and the height
                        spread of the statics (a rough flatness measure)

Used by tools/settlements_pick.py and tools/clutterfile.py (SETTLEMENTS.md says how).
"""
import json, re, struct, sys, zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nv_own  # noqa: E402

WORLD = 0x000DA726  # WastelandNV, the Mojave
COMP = 0x40000
REF_TYPES = ('REFR', 'ACHR', 'ACRE', 'PGRE', 'PMIS')
MARKER_TYPES = {0: 'none', 1: 'city', 2: 'settlement', 3: 'encampment', 4: 'natural landmark', 5: 'cave', 6: 'factory',
                7: 'monument', 8: 'military', 9: 'office', 10: 'town ruins', 11: 'urban ruins', 12: 'sewer ruins',
                13: 'metro', 14: 'vault'}


def subs(d):
    o, out, big = 0, [], None
    while o + 6 <= len(d):
        t = d[o:o + 4].decode('latin1')
        n = struct.unpack_from('<H', d, o + 4)[0]
        if t == 'XXXX':
            big = struct.unpack_from('<I', d, o + 6)[0]
            o += 6 + n
            continue
        if big is not None:
            n, big = big, None
        out.append((t, d[o + 6:o + 6 + n]))
        o += 6 + n
    return out


def walk(b, o, end, world):
    while o < end:
        t = b[o:o + 4]
        size = struct.unpack_from('<I', b, o + 4)[0]
        if o + size + (24 if t != b'GRUP' else 0) > end or t == b'GRUP' and size < 24:
            raise ValueError('cut short')
        if t == b'GRUP':
            label = struct.unpack_from('<I', b, o + 8)[0]
            gt = struct.unpack_from('<i', b, o + 12)[0]
            yield from walk(b, o + 24, o + size, label if gt == 1 else world)
            o += size
            continue
        flags, fid = struct.unpack_from('<II', b, o + 8)
        d = b[o + 24:o + 24 + size]
        if flags & COMP:
            try:
                d = zlib.decompress(d[4:])
            except zlib.error:
                d = b''
        yield t.decode('latin1'), fid, flags, d, world
        o += 24 + size


def u32(v, off=0):
    return struct.unpack_from('<I', v, off)[0] if len(v) >= off + 4 else None


def main():
    args = sys.argv[1:]
    out = Path('nvws-data')
    if '--out' in args:
        k = args.index('--out')
        out = Path(args[k + 1])
        del args[k:k + 2]
    base = {}      # form id: (record type, EDID)
    targets = set()
    byid = {}      # reference id: its record (the last file's)
    order = []     # load order: file names, lower case
    for esm in args:
        try:
            b = open(esm, 'rb').read()
            hs = subs(b[24:24 + struct.unpack_from('<I', b, 4)[0]])
            masters = [nv_own.ansi(v.rstrip(b'\0')).lower() for k, v in hs if k == 'MAST']
            order.append(Path(esm).name.lower())
            slots = [order.index(mn) for mn in masters] + [len(order) - 1]  # a form id's top byte -> load-order slot

            def g(fid):  # a file's form id -> the load-order id
                hi = fid >> 24
                return (slots[min(hi, len(slots) - 1)] << 24) | (fid & 0xFFFFFF)
            start = 24 + struct.unpack_from('<I', b, 4)[0]
            n0 = len(byid)
            for t, fid, fl, d, world in walk(b, start, len(b), 0):
                fid = g(fid)
                s = subs(d)
                for k, v in s:  # what names a specific form
                    if k in ('SCRO', 'XESP', 'XLKR') and len(v) >= 4:
                        targets.add(g(u32(v)))
                    elif k == 'CTDA' and len(v) >= 24:
                        targets.update(g(x) for x in (u32(v, 8), u32(v, 12), u32(v, 20)) if x)
                    elif k in ('PLDT', 'PLD2', 'PTDT', 'PTD2') and len(v) >= 8:
                        targets.add(g(u32(v, 4)))
                if t not in REF_TYPES:
                    m = dict(s)
                    if 'EDID' in m or fid not in base:
                        base[fid] = (t, m.get('EDID', b'').rstrip(b'\0').decode('cp1252', 'replace'))
                    continue
                if g(world) != WORLD:
                    continue
                if fl & 0x20:  # deleted by this file
                    byid.pop(fid, None)
                    continue
                m = dict(s)
                if len(m.get('DATA', b'')) < 24 or 'NAME' not in m:
                    continue
                r = ref(fid, t, fl, m, g)
                r['src'] = Path(esm).name
                byid[fid] = r
            print('%s: %d masters, %d Mojave references now' % (Path(esm).name, len(masters), len(byid)), file=sys.stderr)
        except (ValueError, IndexError, struct.error) as e:
            sys.exit('%s in your load order is damaged (%s). Install it again, or turn it off, then run this again.' % (Path(esm).name, e))
    refs = list(byid.values())
    write(out, refs, base, targets)


def ref(fid, t, fl, m, g):
    p = struct.unpack_from('<6f', m['DATA'])
    r = dict(id='%08X' % fid, t=t, base='%08X' % g(u32(m['NAME'])), pos=[round(x, 1) for x in p[:3]],
             rotz=round(p[5], 3), persistent=bool(fl & 0x400), disabled=bool(fl & 0x800), door='XTEL' in m,
             owner='XOWN' in m, script='XSCR' in m or 'SCRO' in m, enable_parent='XESP' in m, linked='XLKR' in m)
    if 'XMRK' in m:
        r['marker'] = m.get('FULL', b'').rstrip(b'\0').decode('cp1252', 'replace')
        r['mtype'] = MARKER_TYPES.get(m['TNAM'][0] if m.get('TNAM') else 0, '?')
    return r


def write(out, refs, base, targets):
    targets.discard(0)
    for r in refs:
        bt = base.get(int(r['base'], 16), ('?', ''))
        r['btype'], r['edid'] = bt
    with open(out / 'mojave_refs.jsonl', 'w') as f:
        for r in refs:
            f.write(json.dumps(r) + '\n')
    (out / 'quest_targets.json').write_text(json.dumps(sorted('%08X' % x for x in targets)))
    # the markers and what is round them
    idx = {}  # 1,000-unit grid
    for r in refs:
        idx.setdefault((int(r['pos'][0] // 1000), int(r['pos'][1] // 1000)), []).append(r)
    with open(out / 'markers.jsonl', 'w') as f:
        for mk in (r for r in refs if 'marker' in r):
            x, y = mk['pos'][0], mk['pos'][1]
            near = [r for gx in range(int(x // 1000) - 3, int(x // 1000) + 4)
                    for gy in range(int(y // 1000) - 3, int(y // 1000) + 4) for r in idx.get((gx, gy), [])
                    if (r['pos'][0] - x) ** 2 + (r['pos'][1] - y) ** 2 <= 3000.0 ** 2]
            actors = [r for r in near if r['t'] in ('ACHR', 'ACRE')]
            stat = [r for r in near if r['btype'] in ('STAT', 'TREE', 'MSTT', 'SCOL') and not r['persistent']]
            zs = sorted(r['pos'][2] for r in stat) or [mk['pos'][2]]
            c = dict(id=mk['id'], name=mk['marker'], mtype=mk['mtype'], pos=mk['pos'], refs=len(near),
                     actors=len(actors), npcs=sum(r['t'] == 'ACHR' for r in actors),
                     persistent_npcs=sum(r['t'] == 'ACHR' and r['persistent'] for r in actors),
                     creatures=sum(r['t'] == 'ACRE' for r in actors), doors=sum(r['door'] for r in near),
                     owned=sum(r['owner'] for r in near), scripted=sum(r['script'] for r in near),
                     enable_parented=sum(r['enable_parent'] for r in near),
                     quest_targeted=sum(int(r['id'], 16) in targets for r in near),
                     containers=sum(r['btype'] == 'CONT' for r in near), statics=len(stat),
                     z_spread=round(zs[int(len(zs) * 0.9)] - zs[int(len(zs) * 0.1)], 0),
                     markers_near=sorted(r['marker'] for r in near if 'marker' in r and r is not mk))
            f.write(json.dumps(c) + '\n')
    print('%d Mojave references, %d bases, %d quest targets, %d markers' %
          (len(refs), len(base), len(targets), sum('marker' in r for r in refs)))


if __name__ == '__main__':
    main()
