#!/usr/bin/env python3
"""settlers_esp.py GAME_DATA: adds the settler faction and the 264 settler NPC_ records (24 faces, 11 of each) to NVWorkshop.esp.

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
itself, friend to PlayerFaction and enemy to NVWSAttackerFaction.

NVWSAttackerFaction (FACT 0xF2F0, ATTACKER): the plugin puts every attacker it spawns in a live settlement attack into it
(ws_attack.inc, AddToFaction). Hidden, no crime (DATA 01 00), ally to itself, enemy to NVWSSettlerFaction and to
PlayerFaction. 0xF2F0 is in this script's range, well above the settlers (0xF201 + i), so the same run replaces it.

The settlers' ACBS Essential flag (0x2) is set (D2, 20 Dec: protected as F4's): the plugin's KillActor hook
(ws_attack.inc KillHook) lets only the player's kills through. Settlers are NPC_ 0xF201 + i, EDID NVWS_Settler_<Role>_<n>. Form IDs to be confirmed
by the starting session: 0xF000+ (components), 0xF0F0 (power light) and 0xF100+ (wires) are taken.

NVWS_Brahmin (CREA 0xF2E0, BRAHMIN): the settlements' brahmin (BRAHMIN.md; F4's WorkshopBrahmin, wp 441), a copy of
New Vegas's plain CrBrahmin (0001CFA2, nvws-data/nv_brahmin_bases.jsonl), written by this script because the run
replaces this whole range. Respawn (ACBS 0x8) cleared, so a dead brahmin stays dead; No Low Level Processing (0x200)
kept set: unloaded, it stands (it has nowhere to go, and can't follow the player); its one package
DefaultStayAtEditorLocation becomes DefaultSandboxLinkedMarker512 (000F37D2, the settlers' kPkgIdle), so it grazes
around the ref the plugin links it to (ws_brahmin.inc: the site's trough, else its bench). Factions (BrahminFaction,
CreatureHitBrahmin, AnimalFriendFaction), its script (CRBrahminScript: cow tipping), death item, combat style and
model are kept, and NVWSBrahminFaction (HERD, below) added: no settler faction (F4's brahmin is a faction-owned workshop actor, and attacks have no brahmin term).

NVWS_StoreCrate (CONT 0xF2E1, STORE_CRATE): the workbench's storage crate (plugin ws_build.inc kStoreCrate; review14
S1), a copy of CrateShippingEmpty (00124824: no respawn, nothing in it) under its own form ID, so the plugin never takes
a CrateShippingEmpty the player builds (costs.txt offers it) for the crate. Its name stays the source's ("Crate").

NVWS_Workbench (ACTI 0xF2E2, WORKBENCH): every settlement's workbench (plugin ws_menu.inc kOwnBench; BENCHES.md D2), a
copy of WorkBench (00075005) under its own form ID, so a WorkBench the player builds (costs.txt N0202) is never taken for
a settlement's. Built here, not by esp.clone, which leaves the script and MODT out: its script (SCRI 0013E11C) runs the
game's crafting menu (the plugin opens the build bar instead). Only the EDID and the prompt differ.

NVWS_PackBrahmin (CREA 0xF2E3, PACK_BRAHMIN): a provisioner's pack brahmin (plugin ws_supply.inc kOwnPack; F4's
CaravanBrahmin, wp 1661-1685). CrBrahmin as NVWS_Brahmin, with CrBrahminPackA's (000A4E5D) NIFZ (brahminpack.nif: the
packs); not PackA itself, whose template (TPLT CrBrahmin, flags 0x19F: base data) would bring back CrBrahmin's ACBS
flags. Respawn (0x8) and No Low Level Processing (0x200) cleared, its script dropped, its one package
DefaultFollowLinkedClose (000A471B): it follows the ref the plugin links it to, its provisioner.

Nothing here is game-derived except form IDs and editor IDs the spec names: the records are copied from the player's
own FalloutNV.esm at run time. Idempotent: our old records (0xF200..0xF2FF: FACT, NPC_, CREA, CONT, ACTI) are replaced, the
rest kept.

  python3 settlers_esp.py GAME/Data          (MOD_INDEX as for components_esp.py)
"""
import os
import struct
import sys
from pathlib import Path

for p in (os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[1] / "f4conv")):
    if p and p not in sys.path:
        sys.path.insert(0, p)
try:
    import nv_own
    import esp  # the shared converter's plugin writer
except ImportError:
    esp = None

BASE = 0xF200            # NVWSSettlerFaction; settlers are BASE + 1 + i
RANGE = (0xF200, 0xF300)  # ours: replaced on every run
COPY_BASE = 0xF600       # 20 Dec (QUESTIONS.md 4a): settler 24 + j is NPC_ COPY_BASE + j, a copy of SETTLERS[j % 24]
COPIES = 11              # 24 * 11 = 264 settlers: 12 settlements at 22 each (plugin ws_settlers.inc kOwnSettlers)
COPY_RANGE = (COPY_BASE, COPY_BASE + 0x100)  # ours too
FACTION_EDID = "NVWSSettlerFaction"
ATTACKER = 0xF2F0        # NVWSAttackerFaction (plugin ws_attack.inc kAttackerFactionLow)
ATTACKER_EDID = "NVWSAttackerFaction"
HERD = 0xF2F1            # NVWSBrahminFaction: every brahmin of ours (devices_esp.py's caravan one too)
HERD_EDID = "NVWSBrahminFaction"
CARAVAN = 0xF7B0         # NVWS_CaravanFaction (devices_esp.py)
BRAHMIN = 0xF2E0         # NVWS_Brahmin (plugin ws_brahmin.inc kOwnBrahmin): between the settlers and ATTACKER
BRAHMIN_SRC = 0x0001CFA2  # CrBrahmin (FalloutNV.esm)
BRAHMIN_EDID = "NVWS_Brahmin"
STORE_CRATE = 0xF2E1     # NVWS_StoreCrate (plugin ws_build.inc kStoreCrate): next to the brahmin
STORE_CRATE_SRC = 0x00124824  # CrateShippingEmpty (FalloutNV.esm)
STORE_CRATE_EDID = "NVWS_StoreCrate"
WORKBENCH = 0xF2E2       # NVWS_Workbench (plugin ws_menu.inc kOwnBench): next to the crate
WORKBENCH_SRC = 0x00075005  # WorkBench (FalloutNV.esm)
WORKBENCH_EDID = "NVWS_Workbench"
PACK_BRAHMIN = 0xF2E3    # NVWS_PackBrahmin (plugin ws_supply.inc kOwnPack)
PACK_BRAHMIN_NIFZ = 0x000A4E5D  # CrBrahminPackA (FalloutNV.esm): its NIFZ only
PACK_BRAHMIN_EDID = "NVWS_PackBrahmin"
FOLLOW_LINKED_CLOSE = 0x000A471B  # DefaultFollowLinkedClose
SANDBOX_LINKED_512 = 0x000F37D2  # DefaultSandboxLinkedMarker512
PLAYER_FACTION = "PlayerFaction"
KEEP_FACTIONS = ("GeneralIdleFaction", "SmokerFaction", "GhoulFaction")
FULL_NAME = "Settler"
NO_LOW_LEVEL = False     # ACBS 0x200 off on every settler (one setting for all): unloaded settlers keep their AI

# AIDT values (FNV): aggression 0 unaggressive, 1 aggressive (attacks enemies on sight); confidence 2 average, 3 brave;
# assistance 1 helps allies, 2 helps friends and allies. 20 Dec (review B12): aggression 1 as F4's WorkshopNPC and
# WorkshopNPCGuard (AIDT byte 0 = 1, not templated); unaggressive guards watched attackers walk in until hit. The
# settlers' enemy faction is NVWSAttackerFaction's, so aggressive means they open fire on a live attack's attackers
AI = {"guard": (1, 3, 2), "other": (1, 2, 1)}
# vMojaveCivilianDialogueFaction: no relations of its own, only the condition of vDialogueMojaveCivilian, whose 97 voiced
# HELLO lines all 14 settler voices have (Howdy, Hey there, gossip that follows the story). With it the kind of person:
# farmer, trader, else villager (0013F8A3)
DIALOGUE = 0x0013F89B
DIALOGUE_ROLE = {"farmer": 0x0013F89F, "merchant": 0x0013F8A1}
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


def all_settlers():
    """SETTLERS, then COPIES - 1 more rounds of it: (source form id, its EDID, role) per settler, in base order."""
    return [SETTLERS[i % len(SETTLERS)] for i in range(len(SETTLERS) * COPIES)]


def settler_edids():
    """[(form id low bits, EDID, role, source EDID)] in order: NVWS_Settler_<Role>_<n>, n counted per role from 1.
    The first 24 keep their ids (BASE + 1 + i: saves made before the copies keep their settlers); the rest COPY_BASE + j."""
    count, out = {}, []
    for i, (src, src_edid, role) in enumerate(all_settlers()):
        count[role] = count.get(role, 0) + 1
        fid = BASE + 1 + i if i < len(SETTLERS) else COPY_BASE + i - len(SETTLERS)
        out.append((fid, "NVWS_Settler_%s_%d" % (ROLE_NAME[role], count[role]), role, src_edid))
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
            ("XNAM", rel((mod_index << 24) | ATTACKER, 1)),      # enemy to the attackers
            ("DATA", bytes([0x01, 0x01, 0, 0]))]                  # hidden from the player; tracks crime
    body = esp.pack_subs(subs)
    return b"FACT" + struct.pack("<III", len(body), 0, me) + struct.pack("<IHH", 0, 15, 0) + body  # form version 15


def attacker_faction_record(esm, mod_index):
    me = (mod_index << 24) | ATTACKER
    rel = lambda fid, reaction: struct.pack("<IiI", fid, 0, reaction)  # XNAM: faction, modifier, combat reaction
    subs = [("EDID", esp.zstr(ATTACKER_EDID)),
            ("FULL", esp.zstr("Settlement Attackers")),
            ("XNAM", rel(me, 2)),                                # ally to itself
            ("XNAM", rel((mod_index << 24) | BASE, 1)),          # enemy to the settlers
            ("XNAM", rel(fact_id(esm, PLAYER_FACTION), 1)),      # enemy to the player
            ("DATA", bytes([0x01, 0x00, 0, 0]))]                  # hidden from the player; no crime
    body = esp.pack_subs(subs)
    return b"FACT" + struct.pack("<III", len(body), 0, me) + struct.pack("<IHH", 0, 15, 0) + body


def herd_faction_record(esm, mod_index):
    """Whose side the brahmin are on. New Vegas's own (CrBrahmin) are on nobody's: a stray shot in a fight, and settlers who
    are fighting anyway take anyone who isn't their ally or friend for an enemy (IsHostileTo 0x008B06D0): three of them shot
    their own provisioner's pack brahmin while a ghoul was about (Base drivein, night, 24 Dec). Fallout 4's are in
    DomesticAnimalFaction and PlayerFriendFaction. The attackers aren't named: raiders leave them alone, as before."""
    me = (mod_index << 24) | HERD
    rel = lambda fid, reaction: struct.pack("<IiI", fid, 0, reaction)  # (the game makes the other side a friend: 0x005FD850)
    body = esp.pack_subs([("EDID", esp.zstr(HERD_EDID)), ("FULL", esp.zstr("Settlement Brahmin")), ("XNAM", rel(me, 2)),
                          ("XNAM", rel((mod_index << 24) | BASE, 2)), ("XNAM", rel((mod_index << 24) | CARAVAN, 2)),
                          ("XNAM", rel(fact_id(esm, PLAYER_FACTION), 3)), ("DATA", bytes([0x01, 0x00, 0, 0]))])
    return b"FACT" + struct.pack("<III", len(body), 0, me) + struct.pack("<IHH", 0, 15, 0) + body


def in_herd(subs, top):
    """a brahmin's subrecords with NVWSBrahminFaction after its own factions"""
    last = max(i for i, (t, _) in enumerate(subs) if t == "SNAM")
    return subs[:last + 1] + [("SNAM", struct.pack("<IB3s", top | HERD, 0, b"\0\0\0"))] + subs[last + 1:]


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
            for fac in (me_faction, DIALOGUE, DIALOGUE_ROLE.get(role, 0x0013F8A3)):
                out.append(("SNAM", struct.pack("<IB3s", fac, 0, b"\0\0\0")))
            added = True
        if t == "FULL":
            v = esp.zstr(FULL_NAME)
        elif t == "ACBS":
            flags = (struct.unpack_from("<I", v)[0] & ~0x8) | 0x2    # Respawn off; Essential on (D2: protected)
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


def brahmin_record(esm, mod_index):
    """CrBrahmin as NVWS_Brahmin: built here, not by esp.clone, which leaves the script out (cow tipping stays)"""
    h, d = esp.find_record(esm, "CREA", BRAHMIN_SRC)
    out, pkg = [], False
    for t, v in esp.subrecords(d):
        if t == "EDID":
            v = esp.zstr(BRAHMIN_EDID)
        elif t == "ACBS":
            v = struct.pack("<I", struct.unpack_from("<I", v)[0] & ~0x8 | 0x200) + v[4:]  # no respawn; low process off
        elif t == "PKID":
            if pkg:
                continue
            v, pkg = struct.pack("<I", SANDBOX_LINKED_512), True
        out.append((t, v))
    if not pkg:
        raise ValueError("CrBrahmin has no PKID to replace")
    body = esp.pack_subs(in_herd(out, mod_index << 24))
    flags = struct.unpack_from("<I", h, 8)[0] & ~esp.COMPRESSED
    return b"CREA" + struct.pack("<III", len(body), flags, (mod_index << 24) | BRAHMIN) + h[16:24] + body


def store_crate_record(esm, mod_index):
    """CrateShippingEmpty as NVWS_StoreCrate: everything kept but the EDID (esp.clone drops MODT; it has no script)"""
    h, d = esp.find_record(esm, "CONT", STORE_CRATE_SRC)
    return esp.clone("CONT", h, d, (mod_index << 24) | STORE_CRATE, STORE_CRATE_EDID)


def workbench_record(esm, mod_index):
    """WorkBench as NVWS_Workbench: every subrecord kept (SCRI and MODT included); its EDID, and the prompt (XATO): E and
    R as at Fallout 4's workbench (R: ws_items.inc)"""
    h, d = esp.find_record(esm, "ACTI", WORKBENCH_SRC)
    out, scri = [], False
    for t, v in esp.subrecords(d):
        if t == "EDID":
            v = esp.zstr(WORKBENCH_EDID)
        scri = scri or t == "SCRI"
        out.append((t, v))
    if not scri:
        raise ValueError("WorkBench has no SCRI: the crafting menu wouldn't open from NVWS_Workbench")
    out = [(t, v) for t, v in out if t != "XATO"] + [("XATO", esp.zstr("Build   R) Transfer"))]
    body = esp.pack_subs(out)
    flags = struct.unpack_from("<I", h, 8)[0] & ~esp.COMPRESSED
    return b"ACTI" + struct.pack("<III", len(body), flags, (mod_index << 24) | WORKBENCH) + h[16:24] + body


def pack_brahmin_record(esm, mod_index):
    """CrBrahmin with CrBrahminPackA's NIFZ as NVWS_PackBrahmin: no respawn, low process on, no script, one PKID"""
    nifz = [v for t, v in esp.subrecords(esp.find_record(esm, "CREA", PACK_BRAHMIN_NIFZ)[1]) if t == "NIFZ"]
    h, d = esp.find_record(esm, "CREA", BRAHMIN_SRC)
    out, pkg = [], False
    for t, v in esp.subrecords(d):
        if t == "EDID":
            v = esp.zstr(PACK_BRAHMIN_EDID)
        elif t == "NIFZ" and nifz:
            v = nifz[0]
        elif t == "ACBS":
            v = struct.pack("<I", struct.unpack_from("<I", v)[0] & ~0x208) + v[4:]
        elif t == "SCRI":
            continue
        elif t == "PKID":
            if pkg:
                continue
            v, pkg = struct.pack("<I", FOLLOW_LINKED_CLOSE), True
        out.append((t, v))
    if not pkg or not nifz:
        raise ValueError("CrBrahmin has no PKID, or CrBrahminPackA no NIFZ")
    body = esp.pack_subs(in_herd(out, mod_index << 24))
    flags = struct.unpack_from("<I", h, 8)[0] & ~esp.COMPRESSED
    return b"CREA" + struct.pack("<III", len(body), flags, (mod_index << 24) | PACK_BRAHMIN) + h[16:24] + body


def records(esm, mod_index=1):
    keep_ids = set()
    for e in KEEP_FACTIONS:
        keep_ids.add(fact_id(esm, e))
    out = [("FACT", faction_record(esm, mod_index)), ("FACT", attacker_faction_record(esm, mod_index)),
           ("FACT", herd_faction_record(esm, mod_index))]
    for (src, _, role), (fid, edid, _, _) in zip(all_settlers(), settler_edids()):
        out.append(("NPC_", settler_record(esm, mod_index, src, fid, edid, role, keep_ids)))
    out.append(("CREA", brahmin_record(esm, mod_index)))
    out.append(("CONT", store_crate_record(esm, mod_index)))
    out.append(("ACTI", workbench_record(esm, mod_index)))
    out.append(("CREA", pack_brahmin_record(esm, mod_index)))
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
    low = struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF
    return RANGE[0] <= low < RANGE[1] or COPY_RANGE[0] <= low < COPY_RANGE[1]


def main():
    data = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    p = data / "NVWorkshop.esp"
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    recs = read_plugin(p.read_bytes()) if p.exists() else []
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    kept = [(t, r) for t, r in recs if not ours(r)]
    new = records(esm, mod_index)
    p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
    print("settlers_esp: %s: %d records kept, %d of ours (%s FACT %06X, %s FACT %06X, %d settlers %06X..%06X, %s CREA "
          "%06X, %s CONT %06X, %s ACTI %06X)" % (p, len(kept), len(new), FACTION_EDID, BASE, ATTACKER_EDID, ATTACKER,
                                                 len(all_settlers()), BASE + 1, COPY_BASE + len(all_settlers()) - len(SETTLERS) - 1, BRAHMIN_EDID, BRAHMIN,
                                                 STORE_CRATE_EDID, STORE_CRATE, WORKBENCH_EDID, WORKBENCH))
    print("settlers_esp: and %s CREA %06X" % (PACK_BRAHMIN_EDID, PACK_BRAHMIN))


if __name__ == "__main__":
    main()
