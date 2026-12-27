#!/usr/bin/env python3
"""powerfile.py [OUT]: writes Data\\NVWorkshop\\power.txt, the power table the plugin reads (ws_power.inc),
from the pieces' Fallout 4 values (nvws-data/workshop_values.jsonl: power_made, power_needed,
power_reach and the keywords). Game-derived: copy it into the lab's Data\\NVWorkshop\\, never into git.

Lines:
  @wire <k> <length>                         the wire meshes (components_esp.WIRE_LEN)
  @light <light form, FE...>                  the light a powered light piece switches on (NVWS_PowerLight)
  <piece fid, 6 hex> <made> <needed> <reach> <conn> <light> <snap> <sw>  ; <edid>
    conn 1: the piece takes wires (F4's WorkshopPowerConnection keyword; wires meet its P-WS-Snap point);
    conn 0 with needed > 0: powered without a wire, by a powered conduit or pylon within that one's reach;
    light 1: a light (EDID with "Light" and WorkshopCanBePowered): its light is on while it is powered;
    snap 1: transmits power when snapped (F4's built-in AV WorkshopSnapTransmitsPower, form 0x354, on the base's
      PRPS: "snap_transmits" in workshop_values.jsonl). No base in Fallout4.esm has it (12 Dec scan): all 0;
    sw 1: a switch that interrupts its grid while off (F4: WorkshopSwitchActivatorKeyword and not a power receiver,
      ItemInterruptsPower 0x1401fc360), flipped with E (ws_power.inc): SWITCHES below; sw 2: RECEIVERS;
      sw 3: a receiver nobody switches (the mirror ball: on while a conduit in reach has power, using none).
  @sound <piece fid> <sound, low 24 bits>    the sound a generator makes while it runs

  python3 powerfile.py [nvws-data/power.txt]
"""
import json
import os
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from components_esp import LIGHT_ID, SOUND_BASE, WIRE_LEN  # noqa: E402
import turrets_esp  # noqa: E402  (the turrets: power needed)

D = Path(os.environ.get("NVWS_DATA", "nvws-data"))  # D9: the first-run builder's work folder
# Fallout4.esm's bases with WorkshopSwitchActivatorKeyword (001690A4) that are not receivers and open and close by the
# player's hand (12 Dec, esmdump objects): the pylon switches, the breaker box and the generators (F4 switches a
# generator off by activating it). Its others: receivers (televisions, jukebox, sirens, radio beacon: their own on and
# off), and the delay, interval and pressure switches and tripwires, which their timers and triggers drive (ws_devices.inc).
SWITCHES = {"WorkshopPowerPylonSwitch01", "WorkshopPowerPylonSwitch02", "WorkshopPowerSwitchbox01", "WorkshopGenerator",
            "WorkshopGeneratorMedium", "WorkshopGeneratorLarge"}
RECEIVERS = {"WorkshopRadioBeacon", "WorkshopJukebox01", "WorkshopSiren01"}  # sw 2: E turns only the piece itself off (23 Dec)
# WorkshopCanBePowered with no power need: on while a conduit in reach has power, using none (23 Dec)
TELEVISIONS = {"WorkshopHighTechTelevision01", "WorkshopTelevision01", "WorkshopTelevision01Table"}
MIRROR_BALL = "WorkshopMirrorBall01"  # the same, with no switch; its mesh's add-on nodes light it (82, 216)
DEVICE_SOUND = {"WorkshopSiren01": 0xF750, **{t: 0xF751 for t in TELEVISIONS}}  # devices_esp.py
# a generator's running sound: components_esp.SOUNDS
RUNNING = {"WorkshopGenerator": 0, "WorkshopGeneratorMedium": 1, "WorkshopGeneratorLarge": 2, "WorkshopGeneratorWindmill": 3}


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else D / "power.txt"
    lines = ["# NVWorkshop power table: tools/powerfile.py (game-derived: never in git)",
             "# <fid> <made> <needed> <reach> <conn> <light> <snap> <sw> ; edid"]
    lines += ["@wire %d %.2f" % (k, L) for k, L in enumerate(WIRE_LEN)]
    lines.append("@light FE%06X" % LIGHT_ID)
    n = {"gen": 0, "user": 0, "conduit": 0, "light": 0}
    for d in [json.loads(l) for l in open(D / "workshop_values.jsonl")] + list(turrets_esp.workshop_values()):
        kw = set(d.get("keywords") or [])
        made, need, reach = d.get("power_made", 0), d.get("power_needed", 0), d.get("power_reach", 0)
        powerable = "WorkshopCanBePowered" in kw
        conn = "WorkshopPowerConnection" in kw
        light = powerable and "light" in d["edid"].lower()
        ball = d.get("f4edid") == MIRROR_BALL
        tv = d.get("f4edid") in TELEVISIONS or ball
        # Fallout 4's light fixtures need power in reach but use none of it (24 Dec; before, 1 each, a guess): they have
        # WorkshopCanBePowered (or the value 0x339 = 1) and no power need (0x330); only the construction light and the
        # light box have one
        if not (made or need or reach or conn or light or tv):
            continue
        snap = int(bool(d.get("snap_transmits")))
        sw = 1 if d.get("f4edid") in SWITCHES else 3 if ball else 2 if tv or d.get("f4edid") in RECEIVERS else 0
        lines.append("%s %g %g %g %d %d %d %d ; %s" % (d["fid"], made, need, reach, int(conn), int(light or tv), snap, sw, d["edid"]))
        if d.get("f4edid") in RUNNING:
            lines.append("@sound %s %06X" % (d["fid"], SOUND_BASE + RUNNING[d["f4edid"]]))
        if d.get("f4edid") in DEVICE_SOUND:
            lines.append("@sound %s %06X" % (d["fid"], DEVICE_SOUND[d["f4edid"]]))
        n["gen"] += made > 0
        n["user"] += need > 0
        n["conduit"] += reach > 0 and not made
        n["light"] += light
    out.write_text("\n".join(lines) + "\n")
    print("power: %d generators, %d users (%d lights), %d conduits/pylons/switches -> %s"
          % (n["gen"], n["user"], n["light"], n["conduit"], out))


if __name__ == "__main__":
    main()
