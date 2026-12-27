#!/usr/bin/env python3
"""outline_esp.py GAME_DATA [--falloff F]: the held piece's outline (12 Dec), closer to Fallout 4's than New Vegas's
own shaders.

Fallout 4 outlines the held or selected piece (bWorkshopShaderOutlineByDefault 1; Workshop::Update sets the colour
through `anonymous namespace'::SetVATShaderColor, 1 placeable, 3 not). New Vegas has no outline pass; its effect
shaders (EFSH) draw a membrane fill and an edge effect, the edge's strength rising toward the silhouette by the edge
falloff. The plugin used fxCateye (green, 0015FF5F) and fxSpotterShader (red, 0015FF60): both are edge-only (fill
persistent alpha 0) with a low falloff (0.8, 0.5) that spreads the colour over the whole surface, and the red one
pulses. FalloutNV.esm's other edge-only shaders (MQ11ff1, MQ11FFDisableFXShader, Flames01) add arcs or fire
(outline_frames.py).

This copies the two into NVWorkshop.esp with the edge narrowed to the silhouette and held steady:
  EFSH 0xF500 NVWS_OutlineOk   fxCateye's colour (4, 255, 4), falloff F (default 2.5), persistent edge alpha 1, no pulse
  EFSH 0xF501 NVWS_OutlineBad  red (255, 48, 48), the same (APPROX(bad-red): fxSpotterShader's own 200, 55, 77 is too dark
                               to read as a thin edge; outline_frames.py, 12 Dec)
  EFSH 0xF502 NVWS_HeldBad     fxCateye itself (the held piece's whole-surface green fill) in red: a held piece that
                               can't go, as F4's red (fxSpotterShader's dark pulsing red barely showed: sbs_r3_2, 13 Dec).
                               APPROX(colour): RED_FILL until an f4w frame of F4's red is measured
  EFSH 0xF508.. NVWS_OutlineTest<k>  the green at the falloffs in TEST_FALLOFFS, for outline_frames.py
Our old records (0xF500..0xF5FF) are replaced, every other record kept. Game-derived output: never in git.
Runs with the converter's esp writer (as border_esp.py):
  python3 tools/outline_esp.py GAME_DATA [--falloff 2.5]
"""
import os
import struct
import sys
from pathlib import Path

for p in (os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[1] / "f4conv")):
    if p and p not in sys.path:
        sys.path.insert(0, p)
import nv_own  # noqa: E402
import esp  # noqa: E402  (the shared converter's plugin writer; read-only use)
from border_esp import read_plugin  # noqa: E402

RANGE = (0xF500, 0xF600)
OK, BAD, HELD_BAD, TEST = 0xF500, 0xF501, 0xF502, 0xF508
SRC_OK, SRC_BAD = 0x0015FF5F, 0x0015FF60
TEST_FALLOFFS = (0.8, 1.5, 3.0, 5.0, 8.0)
RED = (255, 48, 48)
RED_FILL = (255, 4, 4)  # fxCateye's green (4, 255, 4) with red and green swapped
# EFSH DATA (308 bytes): 52 edge falloff, 56 edge colour, 72 edge persistent alpha ratio, 76 edge alpha pulse
# amplitude, 80 its frequency, 88 edge full alpha ratio; 32 fill persistent alpha ratio, 84 fill full alpha ratio
O_FALL, O_EDGEC, O_EPERS, O_EAMP, O_EFREQ, O_EFULLR, O_FPERS, O_FFULLR = 52, 56, 72, 76, 80, 88, 32, 84


def shader(data, colour, falloff):
    d = bytearray(data)
    struct.pack_into("<f", d, O_FALL, falloff)
    d[O_EDGEC:O_EDGEC + 3] = bytes(colour)
    for o, v in ((O_EPERS, 1.0), (O_EFULLR, 1.0), (O_EAMP, 0.0), (O_EFREQ, 0.0), (O_FPERS, 0.0), (O_FFULLR, 0.0)):
        struct.pack_into("<f", d, o, v)
    return bytes(d)


def main():
    data = Path(sys.argv[1])
    falloff = float(sys.argv[sys.argv.index("--falloff") + 1]) if "--falloff" in sys.argv else 2.5
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    new = []
    src = {}
    for sid in (SRC_OK, SRC_BAD):
        h, d = esp.find_record(esm, "EFSH", sid)
        src[sid] = (h, d, dict(esp.subrecords(d))["DATA"])
    green, red = tuple(src[SRC_OK][2][O_EDGEC:O_EDGEC + 3]), RED
    rows = [(OK, "NVWS_OutlineOk", SRC_OK, green, falloff), (BAD, "NVWS_OutlineBad", SRC_BAD, red, falloff)]
    rows += [(HELD_BAD, "NVWS_HeldBad", SRC_OK, RED_FILL, None)]  # (None: fxCateye's own fill, the colour alone changed)
    rows += [(TEST + k, "NVWS_OutlineTest%d" % k, SRC_OK, green, f) for k, f in enumerate(TEST_FALLOFFS)]
    for fid, edid, sid, colour, f in rows:
        h, d, dd = src[sid]
        if f is None:
            dd = dd[:O_EDGEC] + bytes(colour) + dd[O_EDGEC + 3:]
        else:
            dd = shader(dd, colour, f)
        new.append(("EFSH", esp.clone("EFSH", h, d, (mod_index << 24) | fid, edid, set_subs={"DATA": dd})))
        print("outline_esp: %06X %s colour %s falloff %s" % (fid, edid, colour, f if f is not None else "fxCateye's"))
    p = data / "NVWorkshop.esp"
    kept = [(t, r) for t, r in read_plugin(p.read_bytes())
            if not RANGE[0] <= (struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF) < RANGE[1]]
    p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
    print("outline_esp: %s: %d records kept, %d shaders (EFSH %06X..)" % (p, len(kept), len(new), OK))


if __name__ == "__main__":
    main()
