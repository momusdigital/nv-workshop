#!/usr/bin/env python3
"""stat_icons.py F4_DATA GAME_DATA: the build screen's stat bar icons (PEOPLE ... HAPPINESS), drawn from Fallout 4's own
movie (Interface\\Workshop.swf in the player's "Fallout4 - Interface.ba2").

Each stat's sprite holds a text field with a name of its own ("BedsLabel_tf") and, as its other child, the glyph: a
sprite round one filled shape. The shape is filled at 8x and brought down to a white 64x64 picture whose alpha is its
coverage, so the HUD tile draws it in the HUD's colour (systemcolor &hudmain;, ws_menu.inc's F4Layout).

Output: GAME_DATA/textures/nvws/stats/<name>.dds (DXT5, full mip chain). Game-derived: never in git.
"""
import os
import struct
import sys
import zlib
from pathlib import Path

import numpy as np
from PIL import Image, ImageChops, ImageDraw

for p in (os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[1] / "f4conv")):
    if p and p not in sys.path:
        sys.path.insert(0, p)
import ba2  # noqa: E402  (the shared converter's archive reader and DDS writer)
import dds  # noqa: E402

LABELS = {"PeopleLabel_tf": "people", "FoodLabel_tf": "food", "WaterLabel_tf": "water", "PowerLabel_tf": "power",
          "SafetyLabel_tf": "defense", "BedsLabel_tf": "beds", "HappyLabel_tf": "happiness"}
SIZE, FILL, OVER = 64, 58, 8  # the canvas, the glyph's longer side in it, the oversampling


class Bits:
    """an SWF bit field"""

    def __init__(self, d, o=0):
        self.d, self.p = d, o * 8

    def u(self, n):
        v = 0
        for _ in range(n):
            v = v << 1 | (self.d[self.p >> 3] >> (7 - (self.p & 7)) & 1)
            self.p += 1
        return v

    def i(self, n):
        v = self.u(n)
        return v - (1 << n) if n and v >> (n - 1) else v

    def byte(self):
        """the next whole byte's offset"""
        self.p = (self.p + 7) & ~7
        return self.p >> 3


def tags(d):
    o = 0
    while o + 2 <= len(d):
        h = struct.unpack_from("<H", d, o)[0]
        o += 2
        n = h & 63
        if n == 63:
            n = struct.unpack_from("<I", d, o)[0]
            o += 4
        yield h >> 6, d[o:o + n]
        o += n


def movie(d):
    """the tags after the header"""
    if d[:3] == b"CWS":
        d = d[:8] + zlib.decompress(d[8:])
    return d[8 + (5 + 4 * (d[8] >> 3) + 7) // 8 + 4:]


def matrix(b):
    for _ in range(2):  # scale, rotate
        if b.u(1):
            n = b.u(5)
            b.i(n), b.i(n)
    n = b.u(5)
    b.i(n), b.i(n)
    return b.byte()


def styles(b, ver):
    """steps over the fill and line styles; how many fills"""
    d, o, cs = b.d, b.byte(), 4 if ver >= 3 else 3

    def count(o):
        return (struct.unpack_from("<H", d, o + 1)[0], o + 3) if d[o] == 255 else (d[o], o + 1)
    fills, o = count(o)
    for _ in range(fills):
        t = d[o]
        o += 1
        if t == 0:
            o += cs
        elif t in (0x10, 0x12, 0x13):  # a gradient
            o = matrix(Bits(d, o))
            o += 1 + (d[o] & 15) * (1 + cs) + (2 if t == 0x13 else 0)
        else:  # a bitmap
            o = matrix(Bits(d, o + 2))
    lines, o = count(o)
    for _ in range(lines):
        if ver < 4:
            o += 2 + cs
            continue
        flags = d[o + 2]
        o += 4 + (2 if flags & 0x30 == 0x20 else 0)
        if flags & 8:
            raise ValueError("a line with a fill of its own")
        o += 4
    b.p = o * 8
    return fills


def shape(tag, x):
    """DefineShape 1 to 4: every fill's edges, (from, to, curve's control point or None), its inside on one side"""
    ver = {2: 1, 22: 2, 32: 3, 83: 4}[tag]
    b = Bits(x, 2)
    for _ in range(2 if ver == 4 else 1):  # bounds (and the edges' own)
        n = b.u(5)
        for _ in range(4):
            b.i(n)
        b.byte()
    if ver == 4:
        b.p += 8
    fills, base = styles(b, ver), 0
    nf, nl = b.u(4), b.u(4)
    at, f0, f1, edges = (0, 0), 0, 0, {}

    def edge(q, c=None):
        nonlocal at
        if f0:
            edges.setdefault(base + f0, []).append((q, at, c))
        if f1:
            edges.setdefault(base + f1, []).append((at, q, c))
        at = q
    while True:
        if not b.u(1):
            fl = b.u(5)
            if not fl:
                return edges
            if fl & 1:
                n = b.u(5)
                at = (b.i(n), b.i(n))
            if fl & 2:
                f0 = b.u(nf)
            if fl & 4:
                f1 = b.u(nf)
            if fl & 8:
                b.u(nl)
            if fl & 16:
                base, fills = fills, fills + styles(b, ver)
                nf, nl = b.u(4), b.u(4)
        elif b.u(1):
            n = b.u(4) + 2
            if b.u(1):
                d = (b.i(n), b.i(n))
            else:
                d = (0, b.i(n)) if b.u(1) else (b.i(n), 0)
            edge((at[0] + d[0], at[1] + d[1]))
        else:
            n = b.u(4) + 2
            c = (at[0] + b.i(n), at[1] + b.i(n))
            edge((c[0] + b.i(n), c[1] + b.i(n)), c)


def loops(edges):
    """a fill's edges as closed outlines"""
    left = list(edges)
    while left:
        p, q, c = left.pop(0)
        pts = [p]
        while True:
            if c:
                pts += [tuple((1 - t) ** 2 * p[k] + 2 * (1 - t) * t * c[k] + t * t * q[k] for k in (0, 1))
                        for t in (j / 8 for j in range(1, 8))]
            pts.append(q)
            i = next((i for i, e in enumerate(left) if e[0] == q), None)
            if i is None:
                break
            p, q, c = left.pop(i)
        yield pts


def glyph(edges):
    """the filled shape, white on nothing, centred"""
    outlines = [l for es in edges.values() for l in loops(es)]
    xs, ys = [p[0] for l in outlines for p in l], [p[1] for l in outlines for p in l]
    n = SIZE * OVER
    k = FILL * OVER / max(max(xs) - min(xs), max(ys) - min(ys))
    ox, oy = (n - k * (min(xs) + max(xs))) / 2, (n - k * (min(ys) + max(ys))) / 2
    a = Image.new("1", (n, n), 0)
    for l in outlines:  # even-odd: a hole's outline takes its inside out again
        one = Image.new("1", (n, n), 0)
        ImageDraw.Draw(one).polygon([(x * k + ox, y * k + oy) for x, y in l], fill=1)
        a = ImageChops.logical_xor(a, one)
    rgba = np.full((SIZE, SIZE, 4), 255, np.uint8)
    rgba[..., 3] = np.asarray(a.convert("L").resize((SIZE, SIZE), Image.LANCZOS))
    return rgba


def main():
    f4, data = Path(sys.argv[1]), Path(sys.argv[2])
    archive = next(p for p in f4.iterdir() if p.name.lower() == "fallout4 - interface.ba2")
    shapes, sprites = {}, {}  # id -> tag and body; id -> its children (id, name)
    for t, x in tags(movie(ba2.BA2(str(archive)).read("Interface\\Workshop.swf"))):
        if t in (2, 22, 32, 83):
            shapes[struct.unpack_from("<H", x)[0]] = (t, x)
        elif t == 39:
            kids = sprites.setdefault(struct.unpack_from("<H", x)[0], [])
            for tt, y in tags(x[4:]):
                if tt == 26 and y[0] & 2:  # PlaceObject2 with a character (a matrix, then its name)
                    o = matrix(Bits(y, 5)) if y[0] & 4 else 5
                    named = y[0] & 32 and not y[0] & 24
                    kids.append((struct.unpack_from("<H", y, 3)[0], y[o:].split(b"\0")[0].decode("latin1") if named else ""))
    out = data / "textures" / "nvws" / "stats"
    out.mkdir(parents=True, exist_ok=True)
    made = []
    for kids in sprites.values():
        name = next((LABELS[n] for _, n in kids if n in LABELS), None)
        if not name:
            continue
        i = next(i for i, _ in kids if i in sprites and len(sprites[i]) == 1 and sprites[i][0][0] in shapes)
        dds.save(glyph(shape(*shapes[sprites[i][0][0]])), str(out / (name + ".dds")), "DXT5")
        made.append(name)
    if sorted(made) != sorted(LABELS.values()):
        sys.exit("stat_icons: %s of %s found in %s" % (made, sorted(LABELS.values()), archive))
    print("stat_icons: %d icons -> %s" % (len(made), out))


if __name__ == "__main__":
    main()
