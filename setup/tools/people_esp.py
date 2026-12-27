#!/usr/bin/env python3
"""people_esp.py GAME_DATA: how the settlers talk in passing and stand at their work (ws_people.inc), into NVWorkshop.esp.

  PACK 0xF800 post, 0xF801 shop, 0xF802 work, 0xF803 idle: copies of the vanilla packages the settlers' code asks for
       (0017BA1E, 0017BA1E with radius 0 and "offers services", 00123C90, 000F37D2) with "Fallout behavior" (0x1000) and
       all its bits: hellos, conversations, idle chatter. 0017BA1E has the flag and no bit, so nobody on it ever spoke.
  PACK 0xF804 alert: the raid's (ALERT below).
  GLOB 0xF808 NVWSLastHello: which of our lines was said last (the plugin sets it).
  DIAL HELLO 000000D2, FalloutNV.esm's with our quest NVWSSettlerDialogue (greeting_esp.py) added, and its INFOs, all
       Random: LINES (0xF810..), then the Mojave civilians' own comments on what the player has done (0xF820.., with their
       own conditions), the last raid's (0xF8E0..), then two that end the choice (0xF8F0, F1). Each only for the voices that have it, and only when it
       wasn't the last one said, by anybody.

  FURN the beds on New Vegas's own meshes get every side the mesh has: New Vegas has a record a side (VBedSingle01,
       VBedSingle01L01), Fallout 4's beds are got into from both. The plugin shuts a side a wall stands at (BedSides).

The words, conditions and voices are read from the player's own FalloutNV.esm and voice archives: this file holds form ids
only. A line's .ogg and .lip go to Data\\Sound\\Voice\\NVWorkshop.esp\\<voice type>\\. Idempotent: 0xF800..0xF8FF, HELLO and
that voice folder's files are replaced. Run after settlers_esp.py and greeting_esp.py (firstrun/build.py's esps step)."""
import re
import struct
import sys
import zlib
from pathlib import Path

import containers_esp  # noqa: F401  (puts the converter's plugin writer on the path)
import esp  # noqa: E402
import nv_own  # noqa: E402
from components_esp import read_plugin  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "lanes" / "tools"))
import greeting_esp as g  # noqa: E402

RANGE = (0xF800, 0xF900)
HELLO, MOJAVE = 0x000000D2, 0x0013FB74       # the topic; vDialogueMojaveCivilian
PACKS = [(0xF800, "NVWSPost", 0x0017BA1E, 0, None), (0xF801, "NVWSShop", 0x0017BA1E, 1, 0),
         (0xF802, "NVWSWork", 0x00123C90, 0, None), (0xF803, "NVWSIdle", 0x000F37D2, 0, None)]
# Fallout 4's WorkshopAlertSandbox 0024974B, for a raid announced while the player is away: a copy of the idle package with
# the weapon drawn, and of the sandbox's habits only the wandering. F4's goes round WorkshopLinkHome within 15,000 units and
# at a fast walk. APPROX(alert-radius): 2,000 here, so that nobody wanders out of a settlement (no fast walk in New Vegas)
ALERT = (0xF804, "NVWSAlert", 0x000F37D2, 2000)
WEAPON_DRAWN, ONLY_WANDER = 0x800000, 0x1F   # PKDT: the flag; no eating, sleeping, conversation, idle markers, furniture
LAST = 0xF808
# our lines, by the INFOs whose voices they use (the first one a voice type has); hours: said from, to
LINES = [([0x17529A], None), ([0x17529D], None), ([0x15A548, 0x1753D4], None), ([0x15A549], None), ([0x1753D2], None),
         ([0x1753D3], None), ([0x1753D6], None), ([0x1753D7], None), ([0x11BCCA], None), ([0x0E4B46], None),
         ([0x10E3CE], None), ([0x155478], None), ([0x155489], None), ([0x15668A], None), ([0x17529C], (5, 11)),
         ([0x17529B], (17, 22))]
# the last raid, by who came (F4: HELO 0003377E, 14 days): id, the INFO, conditions on 68 Variable07 (attack::AttackerCode),
# 71 Variable10 (days since), 70 Variable09 (1: won, 3 days). Only Fiends have recorded lines in the settlers' voices; the
# other attackers are in the Talk greetings (greeting_esp.py, our own words, no voice)
FIENDS = [(68, "==", 2), (71, "<", 14)]
RAIDS = [(0xF8E0, 0x15477C, FIENDS), (0xF8E1, 0x15477D, FIENDS + [(70, "==", 1)]),
         (0xF8E2, 0x155472, FIENDS + [(70, "==", 1)])]
ENDS = [(0xF8F0, 0, 2), (0xF8F1, 1, 1)]      # LINES' first two again: id, its line, the line after which it is the one
IS_VOICE, GLOBAL, HOUR, AV = 427, 74, 0x38, 14  # GetIsVoiceType, GetGlobalValue, GameHour, GetActorValue
RANDOM, RANDOM_END = 0x02, 0x20


def infos(esm, dial):
    """{form id: subrecords} of a topic's INFOs, in the file's order"""
    out, o, end = {}, 24 + struct.unpack_from("<I", esm, 4)[0], len(esm)
    while o < end:
        size = struct.unpack_from("<I", esm, o + 4)[0]
        if esm[o + 8:o + 12] == b"DIAL":
            r, stop, cur = o + 24, o + size, 0
            while r < stop:
                rs, _, fid = struct.unpack_from("<III", esm, r + 4)
                if esm[r:r + 4] == b"GRUP":
                    if cur == dial:
                        i = r + 24
                        while i < r + rs:
                            n, fl, f = struct.unpack_from("<III", esm, i + 4)
                            d = esm[i + 24:i + 24 + n]
                            out[f] = esp.subrecords(zlib.decompress(d[4:]) if fl & 0x40000 else d)
                            i += 24 + n
                    r += rs
                    continue
                cur = fid
                r += 24 + rs
        o += size
    return out


def first(subs, t):
    return next((v for k, v in subs if k == t), None)


def bed_sides(recs, esm):
    """the FURN records on a New Vegas bed's mesh (nvws\\nv\\, nv_swap.py), with the sleeping sides of all its records"""
    sides = {}
    for _, d in esp.records(esm, "FURN"):
        s = esp.subrecords(d)
        if first(s, "MODL") and first(s, "MNAM") and struct.unpack("<I", first(s, "MNAM"))[0] >> 31:  # a bed's
            m = first(s, "MODL").lower().rsplit(b"\\", 1)[-1]
            sides[m] = sides.get(m, 0) | struct.unpack("<I", first(s, "MNAM"))[0]
    out, n = [], 0
    for t, r in recs:
        s = esp.subrecords(r[24:]) if t == "FURN" else []
        m = first(s, "MODL") or b""
        have = first(s, "MNAM")
        if have and m.lower().startswith(b"nvws\\nv\\") and struct.unpack("<I", have)[0] >> 31:
            want = struct.unpack("<I", have)[0] | sides.get(m.lower().rsplit(b"\\", 1)[-1], 0)
            body = esp.pack_subs([(k, struct.pack("<I", want) if k == "MNAM" else v) for k, v in s])
            r = r[:4] + struct.pack("<I", len(body)) + r[8:24] + body
            n += 1
        out.append((t, r))
    return out, n


def main():
    data = Path(sys.argv[1])
    p = data / "NVWorkshop.esp"
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    recs = [(t, r) for t, r in read_plugin(p.read_bytes())
            if not (t == "DIAL" and struct.unpack_from("<I", r, 12)[0] == HELLO)
            and not RANGE[0] <= struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF < RANGE[1]]
    recs, beds = bed_sides(recs, esm)
    mine = 0x01000000
    # the settlers' voice types, and which of them each vanilla HELLO is recorded in
    voice = {}
    names = {esp.form_id(h): first(esp.subrecords(d), "EDID").rstrip(b"\0").decode() for h, d in esp.records(esm, "VTYP")}
    for t, r in recs:
        low = struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF
        if t == "NPC_" and (0xF200 < low < 0xF2E0 or 0xF600 <= low < 0xF6F0):
            v = first(esp.subrecords(r[24:]), "VTCK")
            if v:
                f = struct.unpack("<I", v)[0]
                voice[names[f].lower()] = f
    have = {}  # INFO -> {voice type name: (archive, its file)}
    for b in nv_own.Data(data, nv_own.VOICES).arcs:
        for n in b.names("sound\\voice\\falloutnv.esm\\*_hello_*_1.ogg"):
            w = n.lower().split("\\")
            m = re.search(r"_([0-9a-f]{8})_1\.ogg$", w[4])
            if m and w[3] in voice:
                have.setdefault(int(m[1], 16) & 0xFFFFFF, {})[w[3]] = (b, n)
    said = infos(esm, HELLO)
    want, texts = [], set()  # (id, [sources], extra conditions, flags, the line's number, the number it must not follow or must)

    def say(fid, sources, conds, last, flags=RANDOM):
        """one INFO of ours: its words from the first source, its voices from all"""
        got = {}
        for s in sources:
            for v, f in have.get(s, {}).items():
                got.setdefault(v, f)
        if not got:
            return
        text = first(said[sources[0]], "NAM1")
        want.append((fid, text, got, conds, last, flags))
        texts.add(text)

    for i, (src, hours) in enumerate(LINES):
        h = [g.ctda(GLOBAL, HOUR, ">=", hours[0]), g.ctda(GLOBAL, HOUR, "<", hours[1])] if hours else []
        say(0xF810 + i, src, h, ("!=", i + 1))
    n = 0
    for f, subs in said.items():
        t = [v for k, v in subs if k == "NAM1"]
        c = [v for k, v in subs if k == "CTDA"]
        if first(subs, "QSTI") == struct.pack("<I", MOJAVE) and c and len(t) == 1 and t[0] not in texts:
            say(0xF820 + n, [f], [v for v in c if struct.unpack_from("<H", v, 8)[0] != IS_VOICE], ("!=", 0x10 + n + 1))
            n += 1
    if 0xF820 + n > RAIDS[0][0]:
        raise ValueError("%d comments don't fit" % n)
    for fid, src, conds in RAIDS:
        say(fid, [src], [g.ctda(AV, p, op, v) for p, op, v in conds], ("!=", fid - 0xF80F))
    for fid, line, after in ENDS:  # one of the two always passes and is never the line said last
        say(fid, LINES[line][0], [], ("==" if line else "!=", 1), RANDOM | RANDOM_END)
    folder = data / "Sound" / "Voice" / "NVWorkshop.esp"
    for old in folder.glob("*/nvwssettlerdialogue_hello_0000f8??_1.*"):
        old.unlink()
    rows, prev, files = [], 0, 0
    for fid, text, got, conds, last, flags in want:
        subs = [("DATA", bytes([1, 0, flags, 0])), ("QSTI", struct.pack("<I", mine | g.BASE)), ("PNAM", struct.pack("<I", prev)),
                ("TRDT", g.TRDT), ("NAM1", text), ("NAM2", b"\0"), ("NAM3", b"\0")]
        subs += [("CTDA", g.ctda(GLOBAL, mine | LAST, last[0], last[1]))] + [("CTDA", c) for c in conds]
        vs = sorted(got)
        subs += [("CTDA", g.ctda(IS_VOICE, voice[v], "==", 1, orf=k < len(vs) - 1)) for k, v in enumerate(vs)]
        subs += [("SCHR", g.EMPTY_SCHR), ("NEXT", b""), ("SCHR", g.EMPTY_SCHR)]
        prev = mine | fid
        rows.append(g.record("INFO", prev, esp.pack_subs(subs)))
        for v in vs:
            b, name = got[v]
            (folder / v).mkdir(parents=True, exist_ok=True)
            for ext in (".ogg", ".lip"):
                try:
                    blob = b.read(name[:-4] + ext)
                except KeyError:
                    continue
                (folder / v / ("nvwssettlerdialogue_hello_%08x_1%s" % (fid, ext))).write_bytes(blob)
                files += 1
    recs.append(("DIAL", g.dial_override(esm, HELLO, mine | g.BASE) + g.children_group(HELLO, rows)))
    recs.append(("GLOB", g.record("GLOB", mine | LAST, esp.pack_subs([("EDID", b"NVWSLastHello\0"), ("FNAM", b"f"),
                                                                      ("FLTV", struct.pack("<f", 0.0))]))))
    for fid, edid, base, sells, radius in PACKS + [ALERT[:3] + (WEAPON_DRAWN, ALERT[3])]:
        subs = esp.subrecords(esp.find_record(esm, "PACK", base)[1])
        out = []
        for k, v in subs:
            if k == "EDID":
                v = edid.encode() + b"\0"
            elif k == "PKDT":
                fl = struct.unpack_from("<I", v)[0] | 0x1000 | sells
                v = struct.pack("<I", fl) + v[4:6] + struct.pack("<H", 0x00FF) + v[8:]
                if fid == ALERT[0]:
                    v = v[:8] + struct.pack("<H", ONLY_WANDER) + v[10:]
            elif k == "PLDT" and radius is not None:
                v = v[:8] + struct.pack("<i", radius)
            out.append((k, v))
        recs.append(("PACK", g.record("PACK", mine | fid, esp.pack_subs(out))))
    p.write_bytes(esp.plugin(recs, author="NV Workshop"))
    print("people_esp: %d beds, %d packages, %d lines (%d of them the Mojave's own comments), %d voice files; lines by voice: %s" % (
        beds, len(PACKS) + 1, len(rows), n, files, " ".join("%s %d" % (v, sum(v in w[2] for w in want)) for v in sorted(voice))))


if __name__ == "__main__":
    main()
