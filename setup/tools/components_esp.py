#!/usr/bin/env python3
"""components_esp.py GAME_DATA: adds the mod's own records (form IDs 0xF000 and up) to NVWorkshop.esp.

Power (10 Dec): 33 wire statics NVWS_Wire00..32 (STAT 0xF100 + k, meshes\\nvws\\wire\\wire_kk.nif written by
wiremesh.py: a thin sagging tube along +Y, WIRE_LEN[k] long, so a wire between two points is the shortest mesh at least
that long scaled down by at most 11%), and NVWS_PowerLight (LIGH 0xF0F0, New Vegas's FreesideLight: warm, radius
512), the light a powered light piece switches on. The plugin tells its pieces (below 0xF000) from these by form ID.

Components (wave 2, 10 Dec), MISC items:

  NVWS_Wood      Wood Scrap      a short board (clutter\\junk\\woodplank02.nif)
  NVWS_Cloth     Cloth Scrap     a rag (animobjects\\barkeeprag.nif: no collision, so a dropped one hangs where it falls)
  NVWS_Concrete  Concrete        a cinder block (clutter\\junk\\cinderblock01.nif: fixed collision, likewise)
  NVWS_Plastic   Plastic Scrap   a cafeteria tray (clutter\\cafeteria\\cafeteriatray01.nif)

Each is a clone of a New Vegas MISC (its Pip-Boy icon and sounds: the cutting board, the flour sack, the whet stone, the
toy car) with its own name, model, bounds, value 1 and weight. Form IDs 0xF000 + n in NVWorkshop.esp (the converter's
pieces are 0x800 + n). The data files name them with load slot FE (FE00F000...), which the plugin turns into the esp's
slot (ModID in nvworkshop.cpp), since New Vegas orders plugins by file date and the slot differs between installs.

Run after convert_all.py writes NVWorkshop.esp (convert_all.py also calls records() itself). Idempotent: our
old records (form IDs 0xF000..0xF1FF) are replaced and every other record is kept, so the settlers (settlers_esp.py,
0xF200..) and the greeting quest (greeting_esp.py, 0xF300..) survive a rerun. Writes into GAME_DATA only; nothing here is
game-derived except what it writes.

  python3 components_esp.py GAME/Data
"""
import os
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "f4conv"))
import nv_own  # noqa: E402
try:
    import esp  # the shared converter's plugin writer (on a test machine; costs.py only needs ITEMS)
except ImportError:
    esp = None

BASE = 0xF000
WIRE_BASE = 0xF100
WIRE_LEN = [round(32 * 1.12 ** k, 2) for k in range(33)]  # 32 .. 1,214 units
WIRE_MAX = 1100.0                                        # Fallout 4's fWorkshopWireMaxLength (ws_power.inc kMaxWire)


def wire_sag(L):
    """the share of its length a wire L long hangs in the middle (12 Dec, the port audit): SplineUtils::UpdateSpline
    (0x140200b50) gives a wire's spline the slack fWorkshopSplineMinSlack + (MaxSlack - MinSlack) * (d / MaxLength)^2,
    0.05 short to 0.15 at fWorkshopWireMaxLength (d clamped to it). APPROX(slack-as-sag): F4's bendable spline slack
    is taken as the sag's share of the length."""
    return 0.05 + 0.10 * min(L / WIRE_MAX, 1.0) ** 2
LIGHT_ID, LIGHT_SRC = 0xF0F0, 0x001759D6                 # NVWS_PowerLight: FreesideLight's clone
GLOW = "effects\\ambient\\fxbasicglowbillboard.nif"         # what a lit lamp shows at its bulb (23 Dec: lamps didn't look on)
SOUND_BASE = 0xF0E0                                      # the generators' running sounds (ws_power.inc kSoundLow)
SOUNDS = [0x00171B6D, 0x00174C5C, 0x00152D8F, 0x00100A46]  # New Vegas's: small, medium, large generator, a large fan (turbine)
OWN = (0xF000, 0xF200)                                   # our form IDs (items, the light, wires): replaced on a rerun
STAT_SRC = 0x0005F342                                    # JerseyBarricade01 (spike2_convert's STAT source)
# (EDID, name, source MISC in FalloutNV.esm (icon, sounds), model under meshes\, OBND, value, weight)
ITEMS = [
    ("NVWS_Wood", "Wood Scrap", 0x0003406E, "Clutter\\Junk\\WoodPlank02.NIF", (-24, -5, -2, 24, 5, 2), 1, 1.0),
    ("NVWS_Cloth", "Cloth Scrap", 0x00074EE1, "AnimObjects\\BarKeepRag.NIF", (-7, -5, 1, 8, 7, 4), 1, 0.5),
    ("NVWS_Concrete", "Concrete", 0x0005B6CB, "Clutter\\Junk\\CinderBlock01.NIF", (-17, -10, -11, 17, 10, 11), 1, 2.0),
    ("NVWS_Plastic", "Plastic Scrap", 0x00022110, "Clutter\\Cafeteria\\CafeteriaTray01.NIF", (-30, -22, -1, 31, 22, 3), 1, 0.5),
]


def file_id(i):
    """The id the data files use (slot FE: the plugin resolves it)."""
    return "FE%06X" % (BASE + i)


def by_edid():
    """EDID -> (the files' id, name): for costs.py and clutterfile.py."""
    return {it[0]: (file_id(i), it[1]) for i, it in enumerate(ITEMS)}


def wire_bounds(k):
    L = WIRE_LEN[k]
    return (-2, 0, -int(L * wire_sag(L)) - 2, 2, int(L) + 1, 2)


def records(esm, mod_index=1):
    out = []
    h, d = esp.find_record(esm, "STAT", STAT_SRC)
    for k in range(len(WIRE_LEN)):
        out.append(("STAT", esp.clone("STAT", h, d, (mod_index << 24) | (WIRE_BASE + k), "NVWS_Wire%02d" % k,
                                      set_subs={"MODL": esp.zstr("nvws\\wire\\wire_%02d.nif" % k),
                                                "OBND": struct.pack("<6h", *wire_bounds(k))})))
    h, d = esp.find_record(esm, "LIGH", LIGHT_SRC)
    subs = [x for x in esp.subrecords(d) if x[0] != "MODL"]
    at = [t for t, _ in subs].index("OBND") + 1  # the model's place in the record
    d = esp.pack_subs(subs[:at] + [("MODL", esp.zstr(GLOW))] + subs[at:])
    out.append(("LIGH", esp.clone("LIGH", h, d, (mod_index << 24) | LIGHT_ID, "NVWS_PowerLight")))
    for i, src in enumerate(SOUNDS):
        h, d = esp.find_record(esm, "SOUN", src)
        out.append(("SOUN", esp.clone("SOUN", h, d, (mod_index << 24) | (SOUND_BASE + i), "NVWS_Generator%d" % i)))
    for i, (edid, name, src, model, obnd, value, weight) in enumerate(ITEMS):
        h, d = esp.find_record(esm, "MISC", src)
        data = struct.pack("<if", value, weight)
        out.append(("MISC", esp.clone("MISC", h, d, (mod_index << 24) | (BASE + i), edid, drop=("RNAM",),
                                      set_subs={"FULL": esp.zstr(name), "MODL": esp.zstr(model),
                                                "OBND": struct.pack("<6h", *obnd), "DATA": data})))
    return out


def read_plugin(b):
    """(type, record bytes) of every record in a plugin written by esp.plugin: top-level groups of plain records, except
    that a GRUP inside one (greeting_esp.py's DIAL Topic Children groups) is kept with the record before it, so esp.plugin
    writes it back in place. Without that, the INFO group was read as a record 24 bytes too long, and every rerun copied
    the next top-level group into the DIAL group."""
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


def main():
    data = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    p = data / "NVWorkshop.esp"
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    recs = read_plugin(p.read_bytes())
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    kept = [(t, r) for t, r in recs if not OWN[0] <= (struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF) < OWN[1]]  # ours: replaced
    new = records(esm, mod_index)
    p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
    print("components_esp: %s: %d records kept, %d of ours (%s; %d wires, the power light)"
          % (p, len(kept), len(new), ", ".join("%s %s" % (file_id(i), it[1]) for i, it in enumerate(ITEMS)), len(WIRE_LEN)))


if __name__ == "__main__":
    main()
