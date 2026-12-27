#!/usr/bin/env python3
"""settlers_esp.py GAME_DATA: adds the settler faction and the 24 settler NPC_ records to NVWorkshop.esp.

PHASE2 step 4 (10 Dec), from the settler spec (nvws-data/nv_settler_spec.jsonl, opus-b). Each settler is a new NPC_ copied
from a New Vegas NPC_ (not an override, so quest conditions with GetIsID on the source never match it):

  - its own face (FaceGen), hair, eyes, race, voice, class, stats, skills, inventory and combat style are kept;
  - template link (TPLT) removed and the ACBS template flags cleared (WestsideMilitiaHF and WestsideCitizenHF use one);
  - every faction removed except GeneralIdleFaction, SmokerFaction and GhoulFaction (idles, ghoul behaviour), and
    NVWSSettlerFaction added at rank 0 (the rank is the settlement id; the plugin sets it on the placed reference);
  - AI: aggression unaggressive, confidence average and assistance helps allies; guards confidence brave and assistance
    helps friends and allies. Energy, responsibility, mood and services (the two traders, the Followers doctor) are kept;
  - all AI packages removed (the settlers' own come later) and the script removed (esp.clone leaves SCRI out);
  - ACBS: Respawn (0x8) cleared, so a dead settler stays dead; No Low Level Processing (0x200) cleared on all 24 (one
    setting for every copy, 12 of the 24 sources had it): a settler keeps its AI while its cell is unloaded, which
    provisioners need to walk their lines (SUPPLY_WALK_PLAN.md test 1, tools/walk_unload_test.py). Away, a settler runs
    the last package the plugin gave it (UpdateAI needs its 3D), and every target of those packages is persistent
    (pieces and the bench: ws_build.inc PersistSweep); FULL "Settler" (the spec asks for a settler names list, which
    doesn't exist yet).

NVWSSettlerFaction (FACT 0xF200): hidden from the player, tracks crime (DATA 01 01, as vMojaveCivilianFaction), ally to
itself and friend to PlayerFaction. Settlers are NPC_ 0xF201 + i, EDID NVWS_Settler_<Role>_<n>. Form IDs to be confirmed
by the starting session: 0xF000+ (components), 0xF0F0 (power light) and 0xF100+ (wires) are taken.

Nothing here is game-derived except form IDs and editor IDs the spec names: the records are copied from the player's
own FalloutNV.esm at run time. Idempotent: our old FACT and NPC_ records (0xF200..0xF2FF) are replaced, the rest kept.

  python3 settlers_esp.py GAME/Data          (MOD_INDEX as for components_esp.py)
"""
import os
import struct
import sys
from pathlib import Path

for p in (os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[2] / "f4conv")):
    if p and p not in sys.path:
        sys.path.insert(0, p)
try:
    import esp  # the shared converter's plugin writer
except ImportError:
    esp = None

BASE = 0xF200            # NVWSSettlerFaction; settlers are BASE + 1 + i
RANGE = (0xF200, 0xF300)  # ours: replaced on every run
FACTION_EDID = "NVWSSettlerFaction"
PLAYER_FACTION = "PlayerFaction"
KEEP_FACTIONS = ("GeneralIdleFaction", "SmokerFaction", "GhoulFaction")
FULL_NAME = "Settler"
NO_LOW_LEVEL = False     # ACBS 0x200 off on every settler (one setting for all): unloaded settlers keep their AI

# AIDT values (FNV): aggression 0 unaggressive; confidence 2 average, 3 brave; assistance 1 helps allies,
# 2 helps friends and allies
AI = {"guard": (0, 3, 2), "other": (0, 2, 1)}
ROLE_NAME = {"guard": "Guard", "farmer": "Farmer", "merchant": "Merchant", "doctor": "Doctor", "worker": "Worker"}

# (source NPC_ form id in FalloutNV.esm, its EDID, role), in the spec's order: settler i gets form id BASE + 1 + i
SETTLERS = [
    (0x00165052, "NVMercenaryMale", "guard"),
    (0x000ED4D1, "CrimsonCaravanGuardAAMTemplate", "guard"),
    (0x0010E707, "VFSBodyguard01", "guard"),
    (0x0015D404, "WestsideMilitiaHF", "guard"),
    (0x000E6058, "188GunrunnerGuardDayA", "guard"),
    (0x00104F02, "GSSettlerAAM", "farmer"),
    (0x0015EC2F, "VVault34SharecropperHM", "farmer"),
    (0x000FE8A0, "1ERefugeeAAM", "farmer"),
    (0x000B8781, "NovacSettler01", "farmer"),
    (0x0015D3F4, "WestsideCitizenHF", "farmer"),
    (0x000ED4D7, "CrimsonCaravaneerAAMTemplate", "merchant"),
    (0x00163CBF, "VES09MerchantFem04", "merchant"),
    (0x0015C4DA, "VES09Merchant01", "merchant"),
    (0x000ED4E0, "NVMedicalStudentAM", "doctor"),
    (0x00126900, "VFSFollowersDoctorAAF", "doctor"),
    (0x001532FD, "NVProspectorMale", "worker"),
    (0x00132F02, "VOVNorthDwellerCMsAged", "worker"),
    (0x0011640C, "VFSFreesideResidentAM01", "worker"),
    (0x00134B1F, "VHDEngineerTemplate", "worker"),
    (0x000942C3, "WastelanderGhoulF1TEMPLATE", "worker"),
    (0x000A59E3, "PrimmResidentFemale1TEMPLATE", "worker"),
    (0x0015E59E, "VFSFreesideLocalResidentHF01", "worker"),
    (0x0011F43A, "VVault21NCRTravelerFluff01a", "worker"),
    (0x0015EC2D, "VVault34SharecropperCF", "farmer"),
]


def settler_edids():
    """[(form id low bits, EDID, role, source EDID)] in order: NVWS_Settler_<Role>_<n>, n counted per role from 1."""
    count, out = {}, []
    for i, (src, src_edid, role) in enumerate(SETTLERS):
        count[role] = count.get(role, 0) + 1
        out.append((BASE + 1 + i, "NVWS_Settler_%s_%d" % (ROLE_NAME[role], count[role]), role, src_edid))
    return out


def fact_id(esm, edid):
    h, _ = esp.by_edid(esm, "FACT", edid)
    return esp.form_id(h)


def faction_record(esm, mod_index):
    me = (mod_index << 24) | BASE
    rel = lambda fid, reaction: struct.pack("<IiI", fid, 0, reaction)  # XNAM: faction, modifier, combat reaction
    subs = [("EDID", esp.zstr(FACTION_EDID)),
            ("FULL", esp.zstr("Settlers")),
            ("XNAM", rel(me, 2)),                                # ally to itself: "helps allies" between settlers
            ("XNAM", rel(fact_id(esm, PLAYER_FACTION), 3)),      # friend to the player
            ("DATA", bytes([0x01, 0x01, 0, 0]))]                  # hidden from the player; tracks crime
    body = esp.pack_subs(subs)
    return b"FACT" + struct.pack("<III", len(body), 0, me) + struct.pack("<IHH", 0, 15, 0) + body  # form version 15


def settler_record(esm, mod_index, src, fid, edid, role, keep_ids):
    h, d = esp.find_record(esm, "NPC_", src)
    me_faction = (mod_index << 24) | BASE
    out, added = [], False
    for t, v in esp.subrecords(d):
        if t in ("TPLT", "PKID"):                     # template link; AI packages (the settlers' own come later)
            continue
        if t == "SNAM":                               # factions: keep the idle ones, drop the rest
            if struct.unpack_from("<I", v)[0] not in keep_ids:
                continue
        if t == "VTCK" and not added:                 # the settler faction goes after the kept factions, as in the source order
            out.append(("SNAM", struct.pack("<IB3s", me_faction, 0, b"\0\0\0")))
            added = True
        if t == "FULL":
            v = esp.zstr(FULL_NAME)
        elif t == "ACBS":
            flags = struct.unpack_from("<I", v)[0] & ~0x8           # Respawn off
            flags = (flags | 0x200) if NO_LOW_LEVEL else (flags & ~0x200)
            v = struct.pack("<I", flags) + v[4:22] + struct.pack("<H", 0)  # template flags cleared
        elif t == "AIDT":
            a, c, s = AI["guard" if role == "guard" else "other"]
            b = bytearray(v)
            b[0], b[1], b[14] = a, c, s                 # aggression, confidence, assistance; energy, mood, services kept
            v = bytes(b)
        out.append((t, v))
    if not added:
        raise ValueError("%s: no VTCK to place the settler faction before" % edid)
    body = esp.pack_subs(out)
    flags = struct.unpack_from("<I", h, 8)[0] & ~esp.COMPRESSED
    rec = b"NPC_" + struct.pack("<III", len(body), flags, (mod_index << 24) | fid) + h[16:24] + body
    return esp.clone("NPC_", rec[:24], body, (mod_index << 24) | fid, edid)  # sets the EDID, drops SCRI and MODT


def records(esm, mod_index=1):
    keep_ids = set()
    for e in KEEP_FACTIONS:
        keep_ids.add(fact_id(esm, e))
    out = [("FACT", faction_record(esm, mod_index))]
    for (src, _, role), (fid, edid, _, _) in zip(SETTLERS, settler_edids()):
        out.append(("NPC_", settler_record(esm, mod_index, src, fid, edid, role, keep_ids)))
    return out


def read_plugin(b):
    """(type, record bytes) of every record in a plugin written by esp.plugin; a GRUP inside a top-level group (a DIAL's
    Topic Children, from greeting_esp.py) stays with the record before it, as in components_esp.read_plugin."""
    (n,) = struct.unpack_from("<I", b, 4)
    o, out = 24 + n, []
    while o < len(b):
        size = struct.unpack_from("<I", b, o + 4)[0]
        t = b[o + 8:o + 12].decode("latin1")
        r, end = o + 24, o + size
        while r < end:
            rs = struct.unpack_from("<I", b, r + 4)[0]
            if b[r:r + 4] == b"GRUP" and r == o + 24:  # a CELL block group (devices_esp.py): an entry of its own
                out.append((t, b[r:r + rs]))
                r += rs
                continue
            if b[r:r + 4] == b"GRUP":  # a DIAL's Topic Children group (its INFOs): keep it with the DIAL before it
                if not out or out[-1][0] != t:
                    raise ValueError("a %s group with no record before it" % t)
                out[-1] = (t, out[-1][1] + b[r:r + rs])  # a group's size includes its 24-byte header
                r += rs
                continue
            out.append((t, b[r:r + 24 + rs]))
            r += 24 + rs
        o += size
    return out


def ours(r):
    return RANGE[0] <= (struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF) < RANGE[1]


def main():
    data = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    p = data / "NVWorkshop.esp"
    esm = (data / "FalloutNV.esm").read_bytes()
    recs = read_plugin(p.read_bytes()) if p.exists() else []
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    kept = [(t, r) for t, r in recs if not ours(r)]
    new = records(esm, mod_index)
    p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
    print("settlers_esp: %s: %d records kept, %d of ours (%s FACT %06X, %d settlers %06X..%06X)"
          % (p, len(kept), len(new), FACTION_EDID, BASE, len(SETTLERS), BASE + 1, BASE + len(SETTLERS)))


if __name__ == "__main__":
    main()
