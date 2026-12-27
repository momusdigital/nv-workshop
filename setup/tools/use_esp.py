#!/usr/bin/env python3
"""use_esp.py GAME_DATA: the settlement pieces Fallout 4 lets the player use by hand, usable in New Vegas too (23 Dec, the
creator: "the water pumps in the ground aren't something you can interact with"). The converter writes them as statics;
this makes each one's STAT record in NVWorkshop.esp an ACTI with the same form id, bounds and mesh, so the game shows its own
prompt and pieces already built work too. ws_use.inc does what they do, from Data\\NVWorkshop\\use.txt, written here:

  crop     F4's FLOR pieces: picked by hand ("Pick Maize", the prompt and sound of New Vegas's own plants); the item is
           stores.txt's @produce
  pump     F4's drinkFromFountainScript: New Vegas's purified water (WNAM), drunk as at its fountains; no plugin code
  bell     F4's WorkshopSendEventOnActivateScript + WorkshopSummonedByBell
  radio    a table radio on one of New Vegas's stations (RNAM); the game's own on and off
  jukebox  the same, and it needs power
  switch   powerfile.py's SWITCHES (the fuel generators, the switched pylons, the breaker box): on and off
  bench    the armor bench: New Vegas's workbench menu. APPROX(armor-bench): F4's changes a suit's parts, which New Vegas
           has none of
  DEVICES  ws_devices.inc's; those with a prompt here become activators, the others (F4 blocks their use) stay statics
  station  a crafting station: the workbench's goods are at hand while its menu is up (ws_items.inc)

Run after containers_esp.py, any number of times (firstrun/build.py's esps step)."""
import struct
import sys
from pathlib import Path

import containers_esp  # noqa: F401  (puts the converter's plugin writer on the path)
import esp  # noqa: E402
import nv_own  # noqa: E402
from components_esp import read_plugin  # noqa: E402
from powerfile import SWITCHES  # noqa: E402

PICK, DRINK, RADIO, BELL = 0x00178878, 0x000A538B, 0x00036C2A, 0x000710A0  # OBJPickPlant, the fountains', the radios', AMBElevatorBell
WATER = 0x00020D75                                                          # d1PurifiedWater0r30h (WATR)
RNV, MOJAVE = 0x0014DF02, 0x0016B46F                                        # Radio New Vegas, Mojave Music Radio
WORKBENCH = 0x00075005                                                      # its script opens the workbench recipes
# F4 editor id -> what it is, its prompt (None: not used by hand)
DEVICES = {"WorkshopSiren01": ("siren", "Switch"), "WorkshopRadioBeacon": ("toggle", "Switch"),
           "WorkshopHighTechTelevision01": ("toggle", "Switch"), "WorkshopTelevision01": ("toggle", "Switch"),
           "WorkshopTelevision01Table": ("toggle", "Switch"), "WorkshopLightbox01": ("lightbox", "Cycle Color"),
           "WorkshopSwitchDelay01": ("delayon", "Reset"), "WorkshopSwitchDelay02": ("delayoff", "Reset"),
           "WorkshopSwitchInterval01": ("interval", None), "WorkshopPowerCounter01": ("counter", None),
           "WorkshopPressurePlate01": ("plate", None), "WorkshopTripwireLaser01": ("tripwire", "Arm or Trip"),
           "WorkshopTripwireLaser02": ("tripwire", "Arm or Trip"), "WorkshopTrapFlamethrower01": ("trapflame", None),
           "WorkshopTrapElectricalArc01": ("traparc", None), "WorkshopTrapRadiation": ("traprad", None),
           "WorkshopPoweredSpeaker01": ("speaker", None), "WorkshopTerminal": ("terminal", "Use"),
           "WorkshopFastTravelTarget": ("mat", None)}
STATION = {"RadioFreedomReceiverOff": MOJAVE, "WorkshopJukebox01": MOJAVE}


def kind_of(row):
    e = row["f4edid"]
    if e in DEVICES:
        return DEVICES[e][0]
    if e == "WorkbenchArmorA":
        return "bench"
    if row["type"] == "FLOR":
        return "crop"
    if e == "WaterPump01Furn":
        return "pump"
    if e.endswith("WorkshopBell01"):
        return "bell"
    if e.startswith("Radio") and "Receiver" in e:
        return "radio"
    if e in SWITCHES:
        return "switch"
    if row["use"] in ("workbench", "campfire"):
        return "station"
    return "jukebox" if e == "WorkshopJukebox01" else None


def main():
    data = Path(sys.argv[1])
    tables = data / "NVWorkshop"
    p = data / "NVWorkshop.esp"
    lines = (tables / "pieces.tsv").read_text(encoding="utf-8", errors="replace").splitlines()
    cols = lines[0].split("\t")
    rows = [dict(zip(cols, l.split("\t"))) for l in lines[1:]]
    want = {int(r["fid"], 16): (r, kind_of(r)) for r in rows if kind_of(r)}
    label, item = {}, {}
    for l in (tables / "menu.tsv").read_text(encoding="cp1252").splitlines()[1:]:
        t = l.split("\t")
        for f in t[4].split(","):
            label.setdefault(int(f, 16), t[3])
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    for l in (tables / "stores.txt").read_text(encoding="cp1252", errors="surrogateescape").splitlines():
        if l.startswith("@produce "):  # the harvest's name in the player's own New Vegas, byte for byte
            piece, it = (int(x, 16) for x in l.split()[1:3])
            item[piece] = dict(esp.subrecords(esp.find_record(esm, "ALCH", it)[1]))["FULL"].rstrip(b"\0")
    script = dict(esp.subrecords(esp.find_record(esm, "ACTI", WORKBENCH)[1]))["SCRI"]
    out, done, text = [], 0, ["# use.txt (tools/use_esp.py): the pieces the player uses by hand: <fid> <kind> ; edid"]
    for t, r in read_plugin(p.read_bytes()):
        fid = struct.unpack_from("<I", r, 12)[0]
        row, kind = want.get(fid & 0xFFFFFF, (None, None))
        if row and kind == "station":  # (the converter's own record, New Vegas's crafting script on it: only listed)
            done += 1
            text.append("%06X %s ; %s" % (fid & 0xFFFFFF, kind, row["edid"]))
            row = None
        if t in ("STAT", "ACTI") and row:
            low = fid & 0xFFFFFF
            prompt = DEVICES.get(row["f4edid"], (None, None))[1]
            if row["f4edid"] in DEVICES and not prompt:
                out.append((t, r))
                done += 1
                text.append("%06X %s ; %s" % (low, kind, row["edid"]))
                continue
            have = dict(esp.subrecords(r[24:]))
            name = label.get(low, "Machine")
            subs = [("EDID", have["EDID"]), ("OBND", have["OBND"]), ("FULL", name.encode("cp1252", "replace") + b"\0"),
                    ("MODL", have["MODL"])]
            if kind == "bench":
                subs.append(("SCRI", script))
            elif prompt:
                if "Tripwire" in row["f4edid"]:  # a shot trips it: health to lose (ws_devices.inc Struck). A record
                    # without a stage that disables leaves its refs unbreakable (0x00475a00); the health keeps it out of reach
                    subs += [("DEST", struct.pack("<iBBH", 1000000, 2, 0, 0)),
                             ("DSTD", struct.pack("<BBBBiIIi", 100, 0, 0, 0, 0, 0, 0, 0)), ("DSTF", b""),
                             ("DSTD", struct.pack("<BBBBiIIi", 0, 1, 1, 2, 0, 0, 0, 0)), ("DSTF", b"")]
                subs.append(("XATO", prompt.encode("cp1252") + b"\0"))
            elif kind != "switch":  # (the plugin plays its click when it flips)
                sound = {"crop": PICK, "pump": DRINK, "bell": BELL}.get(kind, RADIO)
                subs.append(("VNAM", struct.pack("<I", sound)))
            if kind in ("radio", "jukebox"):
                subs.append(("RNAM", struct.pack("<I", STATION.get(row["f4edid"], RNV))))
            if kind == "pump":
                subs.append(("WNAM", struct.pack("<I", WATER)))
            if kind == "crop":
                subs.append(("XATO", b"Pick " + item[low] + b"\0"))
            if kind == "switch":
                subs.append(("XATO", b"Switch On/Off\0"))
            if kind == "bell":
                subs.append(("XATO", b"Ring Bell\0"))
            body = esp.pack_subs(subs)
            r = b"ACTI" + struct.pack("<III", len(body), 0, fid) + r[16:24] + body
            t, done = "ACTI", done + 1
            text.append("%06X %s ; %s" % (low, kind, row["edid"]))
        out.append((t, r))
    if done != len(want):
        raise ValueError("%d of %d usable pieces found in NVWorkshop.esp" % (done, len(want)))
    p.write_bytes(esp.plugin(out, author="NV Workshop"))
    (tables / "use.txt").write_text("\n".join(text) + "\n")
    print("use_esp: %d pieces are used by hand" % done)


if __name__ == "__main__":
    main()
