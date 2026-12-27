#!/usr/bin/env python3
"""menu_tsv.py IN OUT [PIECES_TSV]: the build menu's tree for the plugin (ws_menu.inc), from the lanes' build_menu.jsonl
(lanes/tools/build_menu.py: one entry per F4 recipe, placed by its WorkshopRecipeFilter keyword) to a plain table the
plugin reads, Data\\NVWorkshop\\menu.tsv in the lab's game folder. Hidden entries and entries with no converted piece are
left out. Labels are written in cp1252 (the game's font). Game-derived (names of F4 records): never git.

  python3 tools/menu_tsv.py nvws-data/build_menu.jsonl /tmp/menu.tsv [convfix/out/Data/NVWorkshop/pieces.tsv]

Pieces the converter marks unbuildable (pieces.tsv's `hide` column: a reason, empty to keep) leave the menu; an entry
whose pieces are all hidden is left out. The records and meshes stay, so no form ids move.
  scp /tmp/menu.tsv GAME/Data/NVWorkshop/menu.tsv
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import turrets_esp  # noqa: E402  (the turrets: Defense, a Turrets page)

COLS = ("menu", "page", "sub", "label", "pieces", "needs", "description")


# Wall flags (10 Dec): F4 makes its five flag variants by material swaps, which the converter now applies, so each
# shows its real design. Until then all five drew the same flag and the lanes labelled them all NCR banners.
# Institute, Railroad and Minutemen flags have no place in New Vegas: hidden (pieces.tsv's `hide` column says so in the
# converter's output from 10 Dec 05:55; this set covers an older pieces.tsv). The other two keep new labels.
HIDE_FALLBACK = {"000824", "000825", "000826"}
RELABEL = {
    "000823": ("BOS Wall Banner", "The Brotherhood's sword and gears on cloth; hang it where the scribes can see it."),
    "0008AE": ("Table Radio", "An old set that still pulls in Radio New Vegas."),
    "0008AF": ("Mojave Music Radio", "An old set tuned to Mojave Music Radio, and stuck there."),
    "0008B0": ("Shelf Radio", "A battered receiver that still pulls in Radio New Vegas."),
    "0009DD": ("Settlement Bell", "Ring it and everyone at the settlement comes to it."),
    # the devices (ws_devices.inc): what each does, as Fallout 4's own descriptions say it
    "000A2A": ("Delayed On Switch", "Passes power on a moment after it gets it. Set the wait at a terminal."),
    "000A2B": ("Delayed Off Switch", "Passes power on at once, then cuts it after a moment. Set the wait at a terminal."),
    "000A2C": ("Interval Switch", "Passes power on and off by turns. Set the times at a terminal."),
    "000A06": ("Pressure Plate", "Passes power on while somebody stands on it."),
    "000A33": ("Laser Tripwire", "Needs power. Cross its beam and it passes power on, until somebody arms it again."),
    "0009FD": ("Power Counter", "Passes a pulse of power on once its own has come on ten times. Set the number at a terminal."),
    "0009FE": ("Loudspeaker", "Plays one note when power comes on. Pick the note at a terminal."),
    "0009EE": ("Light Box", "A lit box in seven colors and three strengths. Use it to change them."),
    "000A2F": ("Settlement Terminal", "Sets the switches, light boxes, loudspeakers and tripwires wired to it."),
    "000A0A": ("Alarm Siren", "Switch it on and everyone at the settlement comes to it. Settlers switch it on in a fight."),
    "000A30": ("Arc Trap", "Throws lightning at whoever is near when power comes on. Works once, then needs repair."),
    "000A31": ("Flamethrower Trap", "Burns what stands in front of it when power comes on. Works once, then needs repair."),
    "000A32": ("Radiation Trap", "Floods the ground around it with radiation when power comes on. Works once, then needs repair."),
    "0009E4": ("Fast Travel Mat", "Fast travel to this settlement ends on it."),
    "0008F4": ("Armor Bench", "A workbench like the others here: New Vegas armor has no parts to change."),
    "000A07": ("Radio Beacon", "Calls new settlers in while it has power. Tune your Pip-Boy to it and hear it yourself."),
    "0009DF": ("Caravan Hitching Post", "Caravans stop here to trade, once three people live at the settlement."),
    # descriptions that promised what a piece doesn't do (24 Dec): goods from empty machines, fuel nobody has to bring
    "0009E3": ("Rusted Meal Dispenser", "Pre-War wall box, picked clean years ago. Kick it all you like."),
    "000808": ("Cigarette Machine", "The smokes are long gone, but the cabinet still holds whatever you put in it."),
    "000838": ("Ice Machine", "Hasn't made ice since the War. Keeps your things in one place, if not cold."),
    "000844": ("Milk Vending Machine", "The milk is a memory. The machine makes a decent cupboard."),
    "000805": ("Bobblehead Display", "A stand for small tin heroes. Finding them is up to you."),
    "0009E7": ("Diesel Generator", "Hums like a tired mule and keeps the lights burning late."),
    "0009E6": ("Large Diesel Generator", "A big diesel that still hums long after everything else quits."),
    "0009E8": ("Wind Turbine", "Catches the desert wind for power, day and night, and nobody has to switch it on."),
    "000A2E": ("Table Television", "A little Vault-Tec box for the parlor: one picture, and a hum that passes for talk."),
    "000827": ("Old World Flag", "Stars and stripes from before the bombs: faded, patched, still flying."),
}


# Recipes Fallout 4 itself never shows a player: conditions on the global WorkshopNoEdit (001B0657), 0 in Fallout4.esm
# (the fuse box also asks for an indoor workbench, WorkshopWorkbenchTypeInteriorOnly). They make 100, 20 and 0 power for
# three scrap; until 23 Dec the menu offered them.
NOEDIT = {"workshop_co_PowerInteriorFuseboxNOEDIT", "workshop_co_Power_SI_PowerSourceNOEDIT", "workshop_co_CircuitBreaker_SI_NOEDIT"}
# Pieces whose Fallout 4 job the mod doesn't do yet: the menu says so (KNOWN_ISSUES)
LOOKS_ONLY = {
    "0008FA",                                # power armor station
}


def made_by(path):
    """Fallout 4 editor id -> piece id, from pieces.tsv (the rulings' build_menu.jsonl is older than the last two pieces:
    the water pump had no piece in it, and so no menu entry until 23 Dec)"""
    if not path:
        return {}
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    cols = lines[0].split("\t")
    return {r["f4edid"]: r["fid"].upper().zfill(6) for r in (dict(zip(cols, l.split("\t"))) for l in lines[1:])
            if r.get("status") == "ok" and not r.get("collision", "").startswith("none (marker")}


def hidden_pieces(path):
    """piece ids (6 hex digits, as build_menu.jsonl writes them) pieces.tsv marks hidden"""
    if not path:
        return set(HIDE_FALLBACK)
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    cols = lines[0].split("\t")
    if "hide" not in cols:
        return set(HIDE_FALLBACK)
    h = cols.index("hide")
    out = set()
    for l in lines[1:]:
        t = l.split("\t")
        if len(t) > h and t[h].strip():
            out.add(t[0].strip().upper().zfill(6))
    return out


def clean(s):
    return (s or "").replace("\t", " ").replace("\n", " ").replace("\r", " ").strip()


def main():
    src, dst = sys.argv[1], sys.argv[2]
    hide = hidden_pieces(sys.argv[3] if len(sys.argv) > 3 else None)
    made = made_by(sys.argv[3] if len(sys.argv) > 3 else None)
    rows, skipped, hid = [], 0, 0
    for line in open(src, encoding="utf-8"):
        e = json.loads(line)
        if not e.get("pieces") and e.get("made") in made:
            e["pieces"] = [made[e["made"]]]
        if e.get("hidden") or not e.get("menu") or not e.get("pieces") or e["recipe"] in NOEDIT:
            skipped += 1
            continue
        pieces = [p for p in e["pieces"] if p.upper().zfill(6) not in hide]
        if not pieces:
            hid += 1
            continue
        label, desc = e.get("label") or e.get("made"), e.get("description")
        first = pieces[0].upper().zfill(6)
        if first in RELABEL and (len(pieces) == 1 or first == "000A33"):  # (the tripwire's two lengths are one entry)
            label, desc = RELABEL[first]
        if LOOKS_ONLY.intersection(p.upper().zfill(6) for p in pieces):
            e["needs"] = ["looks"]  # ws_menu.inc F4Info: "For looks only"
        rows.append([clean(e["menu"]), clean(e.get("page")), clean(e.get("sub")), clean(label),
                     ",".join(pieces), ",".join(e.get("needs") or []), clean(desc)])
    rows += turrets_esp.menu_rows()
    with open(dst, "w", encoding="cp1252", errors="replace", newline="\n") as f:
        f.write("\t".join(COLS) + "\n")
        for r in rows:
            f.write("\t".join(r) + "\n")
    print(len(rows), "entries,", skipped, "left out,", hid, "hidden by pieces.tsv ->", dst)


if __name__ == "__main__":
    main()
