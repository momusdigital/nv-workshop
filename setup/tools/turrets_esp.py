#!/usr/bin/env python3
"""turrets_esp.py GAME_DATA: the settlement's two turrets, Laser and Heavy Laser.

Both are New Vegas's own floor sentry (Creatures\\SentryTurret\\SentryTurret.NIF, the Mark II to VIII turret of Helios One
and REPCONN) with its own laser. Fallout 4's other five workshop turrets (machine gun, heavy machine gun, missile,
shotgun, spotlight) are gone since 23 Dec at the creator's word: "let's only have the laser turrets. If it's not already
in Fallout New Vegas in terms of the turrets, let's just get rid of it." New Vegas has no such floor turret, and the
missile turret fired laser bolts. They are in git before that day.

Records: CREA 0xD002 and 0xD003 (kept from the seven, so saves hold their turrets), WEAP 0xD012 and 0xD013, FACT 0xD020,
SPEL 0xD031 and 0xD032. The turrets are clones of New Vegas's CrTurret01 (Mark II Turret: race, abilities, body part data,
combat style CSTurret, package) with:
  - sounds from AudioTemplateSentryTurret (the floor turrets' sound template; CrTurret01 has the ceiling turret's);
  - the sentry mesh (NIFZ), OBND from it, FULL from F4's name, health from F4's Health property (DATA);
  - factions: NVWSTurretFaction (ally of the settlers, friend of the player, enemy of ENEMY_FACTIONS and of a live
    attack's attackers) and NVWSSettlerFaction (settlers_esp.py), so settlers treat it as one of theirs;
  - no destruction stages (CrTurret01's DEST: a blast near the turret ran them down and its mesh vanished);
  - AI: aggression aggressive, confidence foolhardy, assistance helps friends and allies;
  - its weapon (GUNS) and 120 of that weapon's ammo, as New Vegas's NCR turrets carry (without ammo a creature's gun
    never fires).
  - a gun of ours has to be in FalloutNV.esm's EmbeddedWeapons list (FLST 0003A3F1) or a turret never fires it (or
    once and never again): the plugin (NVWorkshop.dll, EmbedGuns) adds ours to it at start-up.
Safety (F4's own values) and power are for ratings.txt (TURRETS below); `python3 turrets_esp.py --ratings` prints the
lines.

Run after convert_all.py --merge, which calls records() itself (as for settlers_esp), or alone to replace our records
(0xD000..0xD0FF) in an existing NVWorkshop.esp. No mesh is written: both are read from the player's own archives.

  python3 turrets_esp.py ~/nvworkshop/convfix/out/Data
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

RANGE = (0xD000, 0xD100)  # ours: replaced on every run
SRC_CREA = 0x0007B235     # CrTurret01, Mark II Turret
AMMO_COUNT = 120          # rounds of the gun's own ammo (as New Vegas's NCR turrets carry)
# Our guns: key -> (form id, EDID, name, source WEAP (model, sounds, ammo, projectile), firing source WEAP (DNAM and DATA: a
# turret gun New Vegas's turrets fire well), DATA damage, DNAM changes {offset: (fmt, v)}). DNAM: spread float at 20,
# projectile form id at 36, projectiles per shot byte 42, minimum range float at 44, fire rate float at 64, shots a second
# float at 88.
def SLOW(rate):
    """APPROX(fire-rate), 13 Dec (the creator: "armour and slower fire"): F4's turret guns do F4's damage a shot now, and
    at New Vegas's rates (12 to 30 shots a second) a Mk VII killed a 500-health deathclaw in under 2 s (the lab). F4's
    rate comes from the weapon's attack animation and instance data (CombatFormulas::CalcWeaponAttacksPerSecond
    0x14065f340), not a record field readable here, so New Vegas's rates are halved or more: DNAM fire rate (64) and
    shots a second (88). Ours only: our own gun copies; New Vegas's turrets keep theirs."""
    return {64: ("f", rate), 88: ("f", rate)}


GUNS = {
    # F4's damage a shot (13 Dec, the creator: "match F4"; the turrets "hardly did any damage"), read from Fallout4.esm: the
    # gun an object template's OMOD adds (Workshop_Turret_Laser 001A6D66, Workshop_Turret_Laser_Assault...), times the
    # perks crDamage125 (laser: x1.25) and crDamage15 (heavy laser: x1.5; entry point Mod Weapon Damage). crRangedDmgPerk
    # adds crRangedDmg only to a weapon with the keyword crWeaponRanged, which no turret gun has.
    "laser": (0xD012, "NVWS_TurretLaserGun", "Turret Laser", 0x0007B23A, 0x0007B23A, 23, SLOW(10.0)),  # TurretMountedLaserGun02: 18 energy x1.25
    "heavylaser": (0xD013, "NVWS_TurretHeavyLaserGun", "Turret Heavy Laser", 0x00166B59, 0x00166B59, 45, {}),  # TurretBubbleLaserGun04: 30 x1.5
}
# F4's DamageResist as New Vegas DT (13 Dec, "armour"): F4 takes hit x min(0.99, max(0.05, (0.15 x hit / DR)^0.365))
# (CombatFormulas::CalcResistedPercentage 0x14065fbe0; fPhysicalDamageFactor 0.15, fPhysicalArmorDmgReductionExp
# 0.365, fPhysicalMin/MaxDamageReduction 0.05 / 0.99); New Vegas takes max(hit - DT, 0.2 x hit). DT fitted to F4's curve
# over hits of 10 to 60 (least squares): DR 10 -> 6, 20 -> 11, 35 -> 19, 45 -> 20. New Vegas's own: Mk III turret 4,
# Protectron 8, Sentry bot 18, Hoover Dam turret 30. Given as an ability (a clone of DeathclawDT, SPEL 0012B892: one
# IncreaseDamageThreshold effect), as New Vegas's creatures have it. APPROX(energy-resist): F4's EnergyResist (10-25) has
# no New Vegas counterpart; the one DT serves every damage type.
DT_SOURCE = 0x0012B892  # DeathclawDT
TURRET_DR = {"NVWS_TurretLaser": 20, "NVWS_TurretHeavyLaser": 35}
DT_FORM = {11: 0xD031, 19: 0xD032}  # threshold -> NVWS_TurretDT<n>'s form id


def dt_from_dr(dr):
    def f4(d):
        return d * max(0.05, min(0.99, (0.15 * d / dr) ** 0.365))
    hits = (10, 15, 20, 30, 40, 60)
    return min(range(0, 41), key=lambda dt: sum((max(d - dt, 0.2 * d) - f4(d)) ** 2 / d for d in hits))


def dt_record(esm, mod_index, dt):
    h, d = esp.find_record(esm, "SPEL", DT_SOURCE)
    subs = []
    for k, v in esp.subrecords(d):
        if k == "EFIT":
            b = bytearray(v)
            struct.pack_into("<I", b, 0, dt)
            v = bytes(b)
        subs.append((k, v))
    return esp.clone("SPEL", h, esp.pack_subs(subs), form(mod_index, DT_FORM[dt]),
                     "NVWS_TurretDT%d" % dt, set_subs={"FULL": esp.zstr("Turret DT %d" % dt)})


COMBAT_SKILL = 100  # F4's NPC weapon damage has no skill factor; New Vegas's is 0.5 + 0.5 x skill/100 (combatformulas.cpp)
SOUNDS = 0x000B2A49       # AudioTemplateSentryTurret (CrTurret01 inherits the ceiling turret's)
SETTLER_FACTION = 0xF200  # settlers_esp.BASE
TURRET_FACTION = 0xD020
ATTACKER_FACTION = 0xF2F0  # settlers_esp.ATTACKER: NVWSAttackerFaction
EMBEDDED_WEAPONS = 0x0003A3F1  # FalloutNV.esm's FLST EmbeddedWeapons: a creature's built-in guns. A gun missing from it
# is never fired by a turret (or once, then never again): the plugin adds ours to the list in memory at start-up
# (settlers' guns: nvworkshop.cpp EmbedGuns; an override of the record here took other mods' guns out of it, 21 Dec).
# The attackers' own factions (the members of every leveled list in nv_attack_lists.jsonl, 11 Dec), enemies of the
# turrets, so they open fire on sight. CreatureFaction is left out: brahmin and other farm animals are in it too, and
# MoleRatFaction (20 Dec, review B8): Mole Rat Ranch's four domesticated mole rats (CrMoleRatDomesticated 0015A942) are
# in it. A mole rat that attacks is still fought: every attacker of a live attack is in NVWSAttackerFaction, an enemy
# below, and the turrets help the settlers (their ally) against anything that attacks them. The human factions
# (Powder Gangers, Fiends, Great Khans, the Legion, Jackals, Vipers) are left out too (D7, the creator 20 Dec: "only
# attackers and hostile creatures"): a turret never starts a fight with a faction the player may be at peace with;
# their raiders are fought as attackers.
ENEMY_FACTIONS = ("NightstalkerFaction", "VCrCoyoteFaction", "GeckoFaction", "VCrGoldenGeckoFaction",
                  "VCrFireGeckoFaction", "VCrGiantRatFaction", "VCrCazadorFaction", "RadscorpionFaction",
                  "VCrGiantRadscorpionFaction", "MantisFaction", "FeralGhoulFaction", "SuperMutantFaction",
                  "DeathclawFaction")
SKEL_DIR = "meshes\\creatures\\sentryturret\\"
# (EDID, name, F4 NPC_ EDID, mesh in SKEL_DIR, GUNS key, health, safety, power, OBND: New Vegas's own, form id)
TURRETS = [
    ("NVWS_TurretLaser", "Laser Turret", "WorkshopTurretLaser", "SentryTurret.NIF", "laser", 90, 8, 2,
     (-33, -46, 0, 33, 46, 107), 0xD002),
    ("NVWS_TurretHeavyLaser", "Heavy Laser Turret", "WorkshopTurretLaserHeavy", "SentryTurret.NIF", "heavylaser", 115, 12, 2,
     (-33, -46, 0, 33, 46, 107), 0xD003),
]


def low(t):
    """a turret's form id without its plugin's byte"""
    return t[9]


def mesh_name(t):
    return t[3]


def form(mod_index, low):
    return (mod_index << 24) | low


def gun_record(esm, mod_index, key):
    """one of GUNS: a clone of its source with the firing source's DNAM and DATA, keeping the source's projectile
    (DNAM +36), then the damage (DATA +12) and DNAM changes given."""
    low, edid, name, src, fire, damage, dnam = GUNS[key]
    h, d = esp.find_record(esm, "WEAP", src)
    proj = dict(esp.subrecords(d))["DNAM"][36:40]
    fd = dict(esp.subrecords(esp.find_record(esm, "WEAP", fire)[1]))
    dn = bytearray(fd["DNAM"])
    dn[36:40] = proj
    for off, (fmt, v) in dnam.items():
        struct.pack_into("<" + fmt, dn, off, v)
    data = bytearray(fd["DATA"])
    struct.pack_into("<h", data, 12, damage)
    return esp.clone("WEAP", h, d, form(mod_index, low), edid,
                     set_subs={"DNAM": bytes(dn), "DATA": bytes(data), "FULL": esp.zstr(name)})


def faction_record(esm, mod_index):
    """NVWSTurretFaction: ally of the settlers' faction, friend of the player, enemy of the attackers' factions; hidden."""
    me = form(mod_index, TURRET_FACTION)
    rel = lambda fid, reaction: struct.pack("<IiI", fid, 0, reaction)  # XNAM: faction, modifier, combat reaction
    fid = lambda e: esp.form_id(esp.by_edid(esm, "FACT", e)[0])
    subs = [("EDID", esp.zstr("NVWSTurretFaction")), ("FULL", esp.zstr("Settlement Turrets")),
            ("XNAM", rel(me, 2)), ("XNAM", rel(form(mod_index, SETTLER_FACTION), 2)), ("XNAM", rel(fid("PlayerFaction"), 3))]
    subs.append(("XNAM", rel(form(mod_index, ATTACKER_FACTION), 1)))  # the live attack's attackers (settlers_esp.py)
    subs += [("XNAM", rel(fid(e), 1)) for e in ENEMY_FACTIONS]
    subs.append(("DATA", bytes([0x01, 0x00, 0, 0])))  # hidden from the player
    body = esp.pack_subs(subs)
    return b"FACT" + struct.pack("<III", len(body), 0, me) + struct.pack("<IHH", 0, 15, 0) + body


def turret_record(esm, mod_index, t):
    edid, name, _, _, weap, health, _, _, obnd, _ = t
    h, d = esp.find_record(esm, "CREA", SRC_CREA)
    out, put_faction = [], False
    for k, v in esp.subrecords(d):
        if k in ("NIFT", "CNTO", "DEST", "DSTD", "DMDL", "DMDT", "DSTF"):
            # texture hashes; the inventory (rebuilt below); CrTurret01's destruction stages, which made our mesh
            # vanish the first time a blast hit the turret (its ref stayed, its 3D went, and it never fired again)
            continue
        if k == "SNAM":
            if not put_faction:
                out.append(("SNAM", struct.pack("<IB3s", form(mod_index, TURRET_FACTION), 0, b"\0\0\0")))
                out.append(("SNAM", struct.pack("<IB3s", form(mod_index, SETTLER_FACTION), 0, b"\0\0\0")))
                put_faction = True
            continue
        if k == "EDID":
            v = esp.zstr(edid)
        elif k == "FULL":
            v = esp.zstr(name)
        elif k == "OBND":
            v = struct.pack("<6h", *obnd)
        elif k == "NIFZ":
            v = esp.zstr(mesh_name(t)) + b"\0"
        elif k == "CSCR":
            v = struct.pack("<I", SOUNDS)
        elif k == "AIDT":
            b = bytearray(v)
            b[0], b[1], b[14] = 1, 4, 2  # aggression, confidence, assistance
            v = bytes(b)
        elif k == "DATA":
            b = bytearray(v)
            struct.pack_into("<h", b, 4, health)
            b[1] = COMBAT_SKILL
            v = bytes(b)
        if k == "AIDT":  # the DT ability (SPLO) goes with the creature's other abilities
            out.append(("SPLO", struct.pack("<I", form(mod_index, DT_FORM[dt_from_dr(TURRET_DR[edid])]))))
        if k == "AIDT":  # the inventory goes before AIDT, as in the source: the gun and its ammo (without
            # ammo a creature's gun never fires: New Vegas's own turrets carry their robot ammo)
            src, wid = GUNS[weap][3], form(mod_index, GUNS[weap][0])
            ammo = struct.unpack_from("<I", dict(esp.subrecords(esp.find_record(esm, "WEAP", src)[1]))["NAM0"])[0]
            out.append(("CNTO", struct.pack("<Ii", ammo, AMMO_COUNT)))
            out.append(("CNTO", struct.pack("<Ii", wid, 1)))
        out.append((k, v))
    body = esp.pack_subs(out)
    flags = struct.unpack_from("<I", h, 8)[0] & ~esp.COMPRESSED
    return b"CREA" + struct.pack("<III", len(body), flags, form(mod_index, low(t))) + h[16:24] + body


def records(esm, mod_index=1):
    out = [("FACT", faction_record(esm, mod_index))]
    out += [("WEAP", gun_record(esm, mod_index, k)) for k in GUNS]
    out += [("SPEL", dt_record(esm, mod_index, v)) for v in DT_FORM]
    out += [("CREA", turret_record(esm, mod_index, t)) for t in TURRETS]
    return out


# F4's recipe (COBJ EDID) per turret: its cost in costs.py
RECIPES = {"NVWS_TurretLaser": "workshop_co_TurretLaser", "NVWS_TurretHeavyLaser": "workshop_co_TurretLaserHeavy"}
# The build menu's line under each (menu.tsv's description)
BLURBS = {"NVWS_TurretLaser": "Runs on the settlement's power and never needs a reload.",
          "NVWS_TurretHeavyLaser": "A bigger lens and a meaner beam. Needs power."}


def workshop_values():
    """the turrets as nvws-data/workshop_values.jsonl entries (its format), which costs.py, ratings.py and
    powerfile.py read after that file's own"""
    for t in TURRETS:
        kw = ["WorkshopCanBePowered", "WorkshopPowerConnection"] if t[7] else []
        yield {"fid": "%06X" % low(t), "edid": t[0], "f4edid": t[2], "type": "CREA", "recipe": RECIPES[t[0]],
               "keywords": kw, "safety": t[6], "power_needed": t[7]}


def menu_rows():
    """menu.tsv rows (menu_tsv.py's columns): Defense, a Turrets page"""
    return [["Defense", "Turrets", "", t[1], "%06X" % low(t), "power" if t[7] else "", BLURBS[t[0]]]
            for t in TURRETS]


def snap_lines():
    """snap.txt's @bounds for each turret (its OBND): build mode's footprint and held height. Without one a turret was
    held, and dropped, 160 units up in the air (11 Dec)."""
    return ["%X @bounds %.2f %.2f %.2f %.2f %.2f %.2f" % (low(t), *t[8]) for t in TURRETS]


def put_snap_lines(data):
    """our @bounds lines into DATA/NVWorkshop/snap.txt (in place of any old ones), when that file is there"""
    p = data / "NVWorkshop" / "snap.txt"
    if not p.exists():
        return
    ours = {"%X" % f for f in range(0xD000, 0xD007)}  # the five that went, too
    keep = [l for l in p.read_text().splitlines() if l.split(" ", 1)[0] not in ours]
    p.write_text("\n".join(keep + snap_lines()) + "\n")


def ratings_lines():
    """ratings.txt lines (tools/ratings.py's format): safety, and power for the powered ones."""
    return ["%06X safety %g%s" % (low(t), t[6], " power 1" if t[7] else "") for t in TURRETS]


def read_plugin(b):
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
            if b[r:r + 4] == b"GRUP":  # a DIAL's Topic Children group (its size counts its header): kept with the DIAL before
                # it, as the other tools do (21 Dec: read as a record, it took what followed into the DIAL group with it)
                out[-1] = (t, out[-1][1] + b[r:r + rs])
                r += rs
                continue
            out.append((t, b[r:r + 24 + rs]))
            r += 24 + rs
        o += size
    return out


def main():
    if "--ratings" in sys.argv:
        print("\n".join(ratings_lines()))
        return
    data = Path(sys.argv[1])
    p = data / "NVWorkshop.esp"
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    kept = [(t, r) for t, r in read_plugin(p.read_bytes())
            if not RANGE[0] <= (struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF) < RANGE[1]
            and struct.unpack_from("<I", r, 12)[0] != EMBEDDED_WEAPONS]
    new = records(esm, mod_index)
    p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
    put_snap_lines(data)
    print("turrets_esp: %s: %d records kept, %d of ours (CREA %s, WEAP %s)"
          % (p, len(kept), len(new), ", ".join("%06X" % low(t) for t in TURRETS), ", ".join("%06X" % g[0] for g in GUNS.values())))


if __name__ == "__main__":
    main()
