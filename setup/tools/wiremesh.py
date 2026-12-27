#!/usr/bin/env python3
"""wiremesh.py GAME_DATA: writes the power wires' meshes, meshes\\nvws\\wire\\wire_00..32.nif (components_esp.WIRE_LEN).

Each is a thin tube (radius 0.7, 6 sides, 16 segments) from (0, 0, 0) along +Y to (0, L, 0), its middle hanging
wire_sag(L) * L below the ends (a parabola: Fallout 4's slack for that length, 5% short to 15% at 1,100 units, 12 Dec),
so a wire scaled down by s (at most 11%) sags about the same share of its length. No collision. The root,
material and shader come from New Vegas's own generator console wire (clutter\\electricbox\\generatorwire01.nif, read
from the player's Fallout - Meshes.bsa), with the trip wire's texture. Writes into GAME_DATA only (never git).

Run with the lab venv's pyffi (f4conv/run.sh's PYTHONPATH):
  PYTHONPATH=~/limbmod/blender/scripts/addons/io_scene_niftools/dependencies \\
    python3 wiremesh.py GAME/Data
"""
import io
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nv_own  # noqa: E402
from components_esp import WIRE_LEN, wire_sag  # noqa: E402
from pyffi.formats.nif import NifFormat  # noqa: E402

TEMPLATE = r"meshes\clutter\electricbox\generatorwire01.nif"
TEXTURE = (b"textures\\traps\\TripWire01.dds", b"textures\\traps\\TripWire01_n.dds")
RADIUS, SIDES, SEGS = 0.7, 6, 16


def tube(L):
    V, N, UV, T = [], [], [], []
    for i in range(SEGS + 1):
        f = i / SEGS
        y = f * L
        z = -4 * wire_sag(L) * L * f * (1 - f)
        for j in range(SIDES):
            a = 2 * math.pi * j / SIDES
            nx, nz = math.cos(a), math.sin(a)
            V.append((RADIUS * nx, y, z + RADIUS * nz))
            N.append((nx, 0.0, nz))
            UV.append((j / SIDES, f * L / 16.0))
    for i in range(SEGS):
        for j in range(SIDES):
            a, b = i * SIDES + j, i * SIDES + (j + 1) % SIDES
            c, d = a + SIDES, b + SIDES
            T += [(a, c, b), (b, c, d)]
    return V, N, UV, T


def build(tpl_bytes, L, name):
    d = NifFormat.Data()
    d.read(io.BytesIO(tpl_bytes))
    root = d.roots[0]
    strips = [c for c in root.children if isinstance(c, NifFormat.NiTriStrips)][0]
    V, N, UV, T = tube(L)
    data = NifFormat.NiTriShapeData()
    data.num_vertices = len(V)
    data.has_vertices = True
    data.vertices.update_size()
    for v, (x, y, z) in zip(data.vertices, V):
        v.x, v.y, v.z = x, y, z
    data.has_normals = True
    data.normals.update_size()
    for n, (x, y, z) in zip(data.normals, N):
        n.x, n.y, n.z = x, y, z
    data.num_uv_sets = 1
    data.bs_num_uv_sets = 1
    data.uv_sets.update_size()
    for uv, (u, w) in zip(data.uv_sets[0], UV):
        uv.u, uv.v = u, w
    data.set_triangles(T)
    data.update_center_radius()
    shape = NifFormat.NiTriShape()
    shape.name = name.encode() + b":0"
    shape.data = data
    shape.num_properties = strips.num_properties
    shape.properties.update_size()
    for i, p in enumerate(strips.properties):
        shape.properties[i] = p
        if isinstance(p, NifFormat.BSShaderPPLightingProperty):
            ts = p.texture_set
            ts.textures[0], ts.textures[1] = TEXTURE
    shape.flags = strips.flags
    shape.rotation.set_identity()
    shape.scale = 1.0
    root.name = name.encode()
    root.num_children = 1
    root.children.update_size()
    root.children[0] = shape
    out = io.BytesIO()
    d.write(out)
    return out.getvalue()


def main():
    data = Path(sys.argv[1])
    tpl = nv_own.Data(data).read(TEMPLATE)
    out = data / "meshes" / "nvws" / "wire"
    out.mkdir(parents=True, exist_ok=True)
    for k, L in enumerate(WIRE_LEN):
        (out / ("wire_%02d.nif" % k)).write_bytes(build(tpl, L, "NVWSWire%02d" % k))
    print("wiremesh: %d wires %.0f-%.0f units -> %s" % (len(WIRE_LEN), WIRE_LEN[0], WIRE_LEN[-1], out))


if __name__ == "__main__":
    main()
