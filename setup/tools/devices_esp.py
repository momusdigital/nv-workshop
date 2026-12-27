#!/usr/bin/env python3
"""devices_esp.py GAME_DATA: what the settlement devices show, play and fire (ws_devices.inc), NVWorkshop.esp records
0xF700..0xF7FF and their meshes, meshes\\nvws\\device\\*.nif. Fallout 4 figures, New Vegas looks and sounds:

  STAT F706         the sparks at a live wire in hand (the game's FXComputerSparks mesh)
       F700, F701   the laser tripwires' beams (WorkshopTripwireLaser01 and 02)
       F702..F704   a television's picture: Fallout 4's "Please Stand By", from the player's own Fallout 4 (F4DATA, as
                    firstrun/build.py sets it; without it, a plain lit screen). APPROX(still-picture): F4's rolls and flickers
       F710..F724   the light box's lit front: seven colours x bright, normal, dim
  LIGH F730..F744   its lights, the same way (New Vegas's FreesideLight, recoloured); F745 a television's; F746 the
                    strobe light's, which pulses (APPROX(strobe): the game's own pulse, not F4's sharp flash)
  SOUN F750, F751   the siren (QSTKlaxonA, made 3D and far reaching) and a television's hiss (AMBTelevisionStaticLP)
       F752, F753   the flamethrower's fire and the arc trap's crackle
       F760..F778   the loudspeaker's 25 notes, C3 to C5: one New Vegas tone at 25 speeds. APPROX(notes): F4 has recordings
  WEAP F780, F781   what the arc trap and the flamethrower fire (PROJ F790..F792): 5 a hit; 10 a hit; F782 is fire that
                    doesn't hurt, between those
  TACT F7A0         the recruitment beacon's radio station, QUST F7A1 and INFO F7A2..F7A8 what it plays: a call for
                    settlers, and New Vegas's own classical records between (Fallout 4's beacon plays classical music
                    round its message too). No model: it stands in the beacon's foot, and the marker's red X it had until
                    26 Dec is drawn there (the creator saw it). APPROX(beacon-voice): the call has no recorded voice: beeps and its words
  CELL F7AE         a room the player never sees, with a marker, REFR F7AD, and REFR F7AF: the station itself, disabled until
                    ws_devices.inc puts it on a working beacon. One ref for good, never placed in play: the game keeps
                    every station it has seen in a list (ms_kRadioStations, 0x004ff150) and takes none out
  FACT F7B0, NPC_ F7B1..F7B6, CREA F7B7   the caravan at a hitching post: a merchant (general, armor, weapons, medicine:
                    trade::kTypes 0, 1, 2, 4), two guards and their pack brahmin

Idempotent: our old records are replaced, the others kept. Needs pyffi (firstrun/build.py's esps step gives it).
Game-derived output: never in git."""
import io
import os
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import border_esp as be  # noqa: E402  (its lit, see-through mesh; the converter's folder on the path)
import esp  # noqa: E402
import nv_own  # noqa: E402
import settlers_esp  # noqa: E402
from components_esp import read_plugin  # noqa: E402
from greeting_esp import EMPTY_SCHR, children_group, dial_override, record  # noqa: E402

RANGE = (0xF700, 0xF800)
STAT_SRC, LIGHT_SRC = 0x0005F342, 0x001759D6
KLAXON, TVHISS, FLAME, ARC, TONE = 0x0009FA42, 0x0002F598, 0x00050F8E, 0x000685B4, 0x00140106
ARC_GUN, ARC_PROJ, FLAME_GUN, FLAME_PROJ, BULLET = 0x000E2BED, 0x000E2C21, 0x0000432D, 0x0003BF0B, 0x0008F20F
SANDBOX_LINKED_512, SETTLERS, ATTACKERS, SERVICES = 0x000F37D2, 0xF200, 0xF2F0, 0x47F
RADIO_HELLO, HOLDING_SRC = 0x00000126, 0x0001EC51  # the topic a station plays; VendorChestsCell
CALL = ["This is an automated message. If you can hear this, there is a settlement near you, and it is taking people in.",
        "We have clean water, food and a bed for anyone willing to work. Follow this signal and you will find us."]
BEEPS = [0x0003F2A0, 0x0004DEE3]
RECORDS = [0x00169BE0, 0x0016B079, 0x00169BEC, 0x0016A7F7, 0x00169BDF]  # MUSNVConcertoGrosso..., as the game plays them
BEACON_RADIUS, BEACON_STATIC = 20000.0, 55.0  # Fallout 4's: clear to 9,000, gone at 20,000
COLOURS = [(255, 40, 30), (255, 130, 20), (255, 220, 60), (60, 255, 70), (60, 110, 255), (180, 60, 255), (255, 250, 235)]
LEVEL = (1.0, 0.6, 0.3)
RADIUS = (512, 384, 256)


def quad(x0, x1, z0, z1, y, n=1):
    """a front facing -Y, n x n, as border_esp.mesh's one strip (its rows joined by empty triangles); y: a number, or a
    picture tube's bulge, y(x, z)"""
    V, UV = [], []
    for j in range(n):
        row = []
        for k in range(n + 1):
            for up in (0, 1):
                f, g = k / n, (j + up) / n
                x, z = x0 + (x1 - x0) * f, z0 + (z1 - z0) * g
                row.append(((x, y(x, z) if callable(y) else y, z), (f, 1 - g)))
        if V:
            row = [(V[-1], UV[-1]), row[0]] + row
        V += [v for v, _ in row]
        UV += [t for _, t in row]
    return V, UV


def tube(front, xc, zc, bx, bz):  # a screen's bulge, 0.4 in front of the mesh's own (measured from the F4 meshes)
    return lambda x, z: front - 0.4 + bx * (x - xc) ** 2 + bz * (z - zc) ** 2


def beam(half, z=48.0, r=0.6):
    """a thin square rod along Y"""
    c = [(-r, z - r), (r, z - r), (r, z + r), (-r, z + r), (-r, z - r)]
    V, UV = [], []
    for x, zz in c:
        V += [(x, -half, zz), (x, half, zz)]
        UV += [(0.5, 0.5), (0.5, 0.5)]
    return V, UV


def write_mesh(template, V, UV, out, tex, colour, solid):
    from pyffi.formats.nif import NifFormat
    be.mesh(template, V, UV, out)
    d = NifFormat.Data()
    d.read(io.BytesIO(out.read_bytes()))
    for b in d.roots[0].tree():
        if isinstance(b, NifFormat.NiTexturingProperty):
            b.base_texture.source.file_name = tex.encode()
        if isinstance(b, NifFormat.BSShaderNoLightingProperty):
            b.file_name = tex.encode()
        if isinstance(b, NifFormat.NiAlphaProperty) and solid:
            b.flags = 236  # no blend, no test
        if isinstance(b, NifFormat.NiMaterialProperty):
            b.emissive_color.r, b.emissive_color.g, b.emissive_color.b = colour
        if isinstance(b, NifFormat.NiTriStripsData):
            for c in b.vertex_colors:
                c.r, c.g, c.b, c.a = colour + (1.0,)
    with open(out, "wb") as f:
        d.write(f)


def textures(data):
    import numpy as np
    import dds
    folder = data / "textures" / "nvws" / "device"
    folder.mkdir(parents=True, exist_ok=True)
    dds.save(np.full((16, 16, 4), 255, np.uint8), str(folder / "white.dds"), "DXT1")
    pic = None
    f4 = os.environ.get("F4DATA")
    if f4:
        try:
            pic = dds.load(nv_own.F4Data(f4).read("textures\\effects\\tvanim\\pleasestandbyfull01_d.dds"))
        except FileNotFoundError:
            pass
    if pic is None:
        print("devices_esp: no F4DATA with the television picture: a plain lit screen")
        pic = np.full((64, 64, 4), 170, np.uint8)
    pic = pic.astype(np.float32)
    lum = pic[:, :, :3].mean(axis=2)
    lum = np.clip((lum - lum.min()) / max(1.0, float(lum.max() - lum.min())), 0, 1) if lum.max() - lum.min() > 1 else lum / 255
    for i, t in enumerate((0.72, 0.85, 0.95)):  # the grey picture as a blue-white screen shows it
        pic[:, :, i] = 235 * t * (0.12 + 0.88 * lum)
    pic[:, :, 3] = 255
    dds.save(pic.astype(np.uint8), str(folder / "standby.dds"), "DXT1")


def sound(esm, src, fid, edid, freq=0, loop=None, reach=None):
    h, d = esp.find_record(esm, "SOUN", src)
    s = dict(esp.subrecords(d))["SNDD"]
    near, far, _, x, flags = struct.unpack_from("<BBbBI", s)
    flags &= ~(0x40 | 0x1 | 0x20)  # in the world, not 2D or a menu's; no random pitch
    flags = flags | 0x10 if loop else flags & ~0x10 if loop is False else flags
    if reach:
        near, far = reach
    atten = struct.unpack_from("<h", s, 8)[0]
    s = struct.pack("<BBbBI", near, far, freq, x, flags) + struct.pack("<h", atten) + s[10:]
    return "SOUN", esp.clone("SOUN", h, d, fid, edid, set_subs={"SNDD": s})


def gun(esm, src, proj_src, fid, pid, edid, damage, speed, reach, flags=None):
    h, d = esp.find_record(esm, "PROJ", proj_src)
    p = bytearray(dict(esp.subrecords(d))["DATA"])
    struct.pack_into("<ff", p, 8, speed, reach)
    if flags is not None:
        struct.pack_into("<H", p, 0, flags)
    proj = "PROJ", esp.clone("PROJ", h, d, pid, edid + "Projectile", set_subs={"DATA": bytes(p)})
    h, d = esp.find_record(esm, "WEAP", src)
    subs = dict(esp.subrecords(d))
    w, n = bytearray(subs["DATA"]), bytearray(subs["DNAM"])
    struct.pack_into("<h", w, 12, damage)
    struct.pack_into("<ff", n, 16, 0.0, 0.0)       # no spread
    struct.pack_into("<I", n, 36, pid)
    c = bytearray(subs["CRDT"])
    struct.pack_into("<h", c, 0, 0)                # no critical hits
    return [proj, ("WEAP", esp.clone("WEAP", h, d, fid, edid, set_subs={"DATA": bytes(w), "DNAM": bytes(n), "CRDT": bytes(c)}))]


def rebuilt(esm, rtype, src, fid, edid, name=None, factions=None, ai=None, nifz=None, services=None, herd=0):
    """a person or a creature of the game's as one of ours: its looks and goods, our package, name and factions"""
    h, d = esp.find_record(esm, rtype, src)
    out, fact, pkg = [], False, False
    for t, v in esp.subrecords(d):
        if t in ("TPLT", "SCRI") or t == "SNAM" and factions is not None:
            continue
        if t in ("VTCK", "AIDT") and factions is not None and not fact:
            out += [("SNAM", struct.pack("<IB3s", x, 0, b"\0\0\0")) for x in factions]
            fact = True
        if t == "PKID":
            if pkg:
                continue
            v, pkg = struct.pack("<I", SANDBOX_LINKED_512), True
        if t == "EDID":
            v = esp.zstr(edid)
        elif t == "FULL" and name:
            v = esp.zstr(name)
        elif t == "NIFZ" and nifz:
            v = nifz
        elif t == "ACBS":  # no respawn (0x8), calculated as it was, low process on (0x200); template flags cleared
            v = struct.pack("<I", struct.unpack_from("<I", v)[0] & ~0x208) + v[4:22] + b"\0\0"
        elif t == "AIDT":
            b = bytearray(v)
            if ai:
                b[0], b[1], b[14] = ai
            if services is not None:
                struct.pack_into("<I", b, 8, services)
            v = bytes(b)
        out.append((t, v))
    if not pkg:
        raise ValueError("%08X has no package to replace" % src)
    if herd:  # a brahmin: on the settlers' and the caravan's side (settlers_esp.py, herd_faction_record)
        out = settlers_esp.in_herd(out, herd)
    return rtype, record(rtype, fid, esp.pack_subs(out))


def caravan(esm, top):
    me = top | 0xF7B0
    rel = lambda fid, reaction: ("XNAM", struct.pack("<IiI", fid, 0, reaction))  # 1 enemy, 2 ally, 3 friend
    player = esp.form_id(esp.by_edid(esm, "FACT", "PlayerFaction")[0])
    out = [("FACT", record("FACT", me, esp.pack_subs(
        [("EDID", esp.zstr("NVWS_CaravanFaction")), ("FULL", esp.zstr("Caravan")), rel(me, 2), rel(top | SETTLERS, 2),
         rel(player, 3), rel(top | ATTACKERS, 1), ("DATA", bytes([0x01, 0x01, 0, 0]))])))]
    # vMojaveCivilianDialogueFaction and its traders': the voiced lines they pass the time with; GeneralIdleFaction
    talk = [me, 0x0013F89B, 0x0013F8A1, 0x000711A6]
    for i, src in enumerate((0x00163CBF, 0x0015C4DA, 0x000ED4D7, 0x000ED4E0)):  # two of the game's Traveling Merchants...
        out.append(rebuilt(esm, "NPC_", src, top | (0xF7B1 + i), "NVWS_CaravanMerchant%d" % i, "Caravan Merchant", talk,
                           (1, 2, 1), services=SERVICES))
    for i, src in enumerate((0x001543C6, 0x001543D5)):  # CrimsonCaravanTraderGuard...
        out.append(rebuilt(esm, "NPC_", src, top | (0xF7B5 + i), "NVWS_CaravanGuard%d" % i, "Caravan Guard",
                           [me, 0x0013F89B, 0x000711A6], (1, 3, 2), services=0))
    nifz = dict(esp.subrecords(esp.find_record(esm, "CREA", 0x000A4E5D)[1]))["NIFZ"]  # CrBrahminPackA's load
    out.append(rebuilt(esm, "CREA", 0x0001CFA2, top | 0xF7B7, "NVWS_CaravanBrahmin", nifz=nifz, herd=top))
    return out


def station(esm, top):
    """New Vegas's radio: a talking activator that is a station (0x20000) and on the air (0x40000000), a quest that runs
    from the start for it alone (GetIsID 72), and lines under RadioHello, picked at random"""
    tact, quest = top | 0xF7A0, top | 0xF7A1
    is_station = struct.pack("<B3xfIIIII", 0, 1.0, 72, tact, 0, 0, 0)
    out = [("TACT", record("TACT", tact, esp.pack_subs(
        [("EDID", esp.zstr("NVWS_BeaconStation")), ("OBND", struct.pack("<6h", -18, -20, 0, 18, 16, 16)),
         ("FULL", esp.zstr("Settlement Recruitment Beacon")),
         ("VNAM", struct.pack("<I", 0x0000002D))]), 0x40020000)),
        ("QUST", record("QUST", quest, esp.pack_subs(
            [("EDID", esp.zstr("NVWSBeaconRadio")), ("FULL", esp.zstr("Settlement Recruitment Beacon")),
             ("DATA", struct.pack("<BB2xf", 0x15, 60, 0.0)), ("CTDA", is_station)])))]
    lines = list(zip(CALL, BEEPS)) + [("", r) for r in RECORDS]
    infos, prev = [], 0
    for i, (text, snd) in enumerate(lines):
        fid = top | (0xF7A2 + i)
        infos.append(record("INFO", fid, esp.pack_subs(
            [("DATA", bytes([7, 0, 0x0A | (0x20 if i == len(lines) - 1 else 0), 0])), ("QSTI", struct.pack("<I", quest)),
             ("PNAM", struct.pack("<I", prev)), ("TRDT", struct.pack("<iiIB3xIB3x", 0, 50, 0, 1, snd, 1)),
             ("NAM1", esp.zstr(text)), ("NAM2", b"\0"), ("NAM3", b"\0"), ("CTDA", is_station),
             ("SCHR", EMPTY_SCHR), ("NEXT", b""), ("SCHR", EMPTY_SCHR)])))
        prev = fid
    out.append(("DIAL", dial_override(esm, RADIO_HELLO, quest) + children_group(RADIO_HELLO, infos)))
    # the room and the station's ref: block and sub-block are the id's last two decimal digits
    cell, low = top | 0xF7AE, 0xF7AE
    group = lambda label, kind, body: b"GRUP" + struct.pack("<IIIHHHH", 24 + len(body), label, kind, 0, 0, 0, 0) + body
    room = [(t, esp.zstr("NVWSHolding") if t == "EDID" else v) for t, v in
            esp.subrecords(esp.find_record(esm, "CELL", HOLDING_SRC)[1]) if t != "FULL"]
    ref = record("REFR", top | 0xF7AF, esp.pack_subs(
        [("EDID", esp.zstr("NVWSBeaconStationRef")), ("NAME", struct.pack("<I", tact)),
         ("XRDO", struct.pack("<fIfI", BEACON_RADIUS, 0, BEACON_STATIC, 0)), ("DATA", b"\0" * 24)]), 0xC00)
    spot = record("REFR", top | 0xF7AD, esp.pack_subs(  # XMarker: where the station waits
        [("NAME", struct.pack("<I", 0x0000003B)), ("DATA", b"\0" * 24)]), 0x400)
    kids = group(cell, 6, group(cell, 8, spot + ref))
    out.append(("CELL", group(low % 10, 2, group(low // 10 % 10, 3, record("CELL", cell, esp.pack_subs(room)) + kids))))
    return out


def ours(t, r):
    if r[:4] == b"GRUP":
        return t == "CELL"  # the esp's one cell
    fid = struct.unpack_from("<I", r, 12)[0]
    return RANGE[0] <= (fid & 0xFFFFFF) < RANGE[1] or r[:4] == b"DIAL" and fid == RADIO_HELLO


def main():
    data = Path(sys.argv[1])
    top = int(os.environ.get("MOD_INDEX", "01"), 16) << 24
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    tmpl = nv_own.Data(data).read(be.TEMPLATE)
    folder = data / "meshes" / "nvws" / "device"
    folder.mkdir(parents=True, exist_ok=True)
    textures(data)
    white, standby = "textures\\nvws\\device\\white.dds", "textures\\nvws\\device\\standby.dds"
    sh, sd = esp.find_record(esm, "STAT", STAT_SRC)
    new = []

    def stat(low, name, geo, tex, colour, solid):
        V, UV = geo
        write_mesh(tmpl, V, UV, folder / (name + ".nif"), tex, colour, solid)
        lo, hi = [min(c) for c in zip(*V)], [max(c) for c in zip(*V)]
        obnd = struct.pack("<6h", *[int(v) - 1 for v in lo], *[int(v) + 1 for v in hi])
        new.append(("STAT", esp.clone("STAT", sh, sd, top | low, "NVWS_Dev_" + name,
                                      set_subs={"MODL": esp.zstr("nvws\\device\\%s.nif" % name), "OBND": obnd})))

    # the F4 meshes' own places: Beam:0, ScreenAnim:0, LightGlow:0 (read 23 Dec)
    stat(0xF700, "beam1", beam(46.0), white, (1.0, 0.05, 0.03), False)
    stat(0xF701, "beam2", beam(110.0), white, (1.0, 0.05, 0.03), False)
    for i, (box, y) in enumerate([((-16.3, 16.3, 52.8, 79.2), tube(-16.5, 0, 66, 0.0172, 0.0150)),
                                  ((-19.2, 18.4, 71.5, 99.2), tube(-10.6, 8, 83, 0.0037, 0.0058)),
                                  ((-19.2, 18.4, 28.2, 55.8), tube(-12.1, 8, 39.7, 0.0037, 0.0058))]):
        stat(0xF702 + i, "screen%d" % i, quad(*box, y, 8), standby, (1.0, 1.0, 1.0), True)
    new.append(("STAT", esp.clone("STAT", sh, sd, top | 0xF706, "NVWS_Dev_sparks",
                                  set_subs={"MODL": esp.zstr("Effects\\TrapComputerSparksFX.NIF"),
                                            "OBND": struct.pack("<6h", -8, -8, -8, 8, 8, 8)})))
    lh, ld = esp.find_record(esm, "LIGH", LIGHT_SRC)
    base = dict(esp.subrecords(ld))["DATA"]

    def light(low, name, radius, rgb, fade, flags=0):
        d = base[:4] + struct.pack("<I3BBI", radius, *rgb, 0, struct.unpack_from("<I", base, 12)[0] | flags) + base[16:]
        new.append(("LIGH", esp.clone("LIGH", lh, ld, top | low, "NVWS_Dev_" + name, set_subs={"DATA": d, "FNAM": struct.pack("<f", fade)})))

    for c, rgb in enumerate(COLOURS):
        for b, k in enumerate(LEVEL):
            stat(0xF710 + c * 3 + b, "face%d%d" % (c, b), quad(-15.4, 15.4, -15.4, 15.4, -4.3), white,
                 tuple(v / 255 * k for v in rgb), True)
            light(0xF730 + c * 3 + b, "light%d%d" % (c, b), RADIUS[b], rgb, 1.5 * k)
    light(0xF745, "lightTV", 160, (150, 185, 220), 0.6)
    light(0xF746, "lightStrobe", 512, (230, 230, 230), 2.0, 0x80)
    new.append(sound(esm, KLAXON, top | 0xF750, "NVWS_Dev_Siren", loop=True, reach=(160, 60)))
    new.append(sound(esm, TVHISS, top | 0xF751, "NVWS_Dev_TVHiss"))
    new.append(sound(esm, FLAME, top | 0xF752, "NVWS_Dev_Flame", loop=True))
    new.append(sound(esm, ARC, top | 0xF753, "NVWS_Dev_Arc"))
    for n in range(25):  # C4 as recorded, an octave down at half speed, up at twice
        new.append(sound(esm, TONE, top | (0xF760 + n), "NVWS_Dev_Note%02d" % n, round(100 * (2 ** ((n - 12) / 12) - 1)),
                         loop=False, reach=(20, 40)))
    new += gun(esm, ARC_GUN, ARC_PROJ, top | 0xF780, top | 0xF790, "NVWS_Dev_ArcTrap", 5, 5000.0, 400.0)
    # the flamer's own flame, fired by a thing and not a person, hits for its first shots and then hardly ever (24 Dec: 30 to 100
    # of 320 on somebody standing still, the game's own flamer too); a bullet that is there at once (hitscan, no flash) always does
    new += gun(esm, FLAME_GUN, BULLET, top | 0xF781, top | 0xF791, "NVWS_Dev_FlameTrap", 10, 23680.0, 300.0, 0x81)
    new += gun(esm, FLAME_GUN, FLAME_PROJ, top | 0xF782, top | 0xF792, "NVWS_Dev_FlameShow", 0, 1000.0, 256.0)

    p = data / "NVWorkshop.esp"
    new += station(esm, top) + caravan(esm, top)
    kept = [(t, r) for t, r in read_plugin(p.read_bytes()) if not ours(t, r)]
    p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
    print("devices_esp: %d records kept, %d of ours" % (len(kept), len(new)))


if __name__ == "__main__":
    main()
