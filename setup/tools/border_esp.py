#!/usr/bin/env python3
"""border_esp.py GAME_DATA: the settlements' build-mode border (11 Dec), Fallout 4's workshop border in New Vegas.

Fallout 4 draws each settlement's edge in build mode as a green wall (Meshes\\Workshop\\WorkshopBorder<Name>01.nif: one
BSTriShape strip of quads round the build area, 256 units tall, standing on the ground; an additive
BSEffectShaderProperty on a plain white texture whose palette (WorkshopBoundaryGrad01) gives alpha 63; vertex colour
green (0, 255, 0), alpha 255 at the ground and 0 at the top; its U-scroll changes nothing on a white texture). This
builds the same wall for each settlement in GAME_DATA\\NVWorkshop\\clutter.txt:

- its line is the @area circle (centre, radius), one column every ~128 units, each standing on New Vegas's terrain
  (LAND heights from FalloutNV.esm, overridden by any later master or plugin in GAME_DATA that changes them), from
  32 units below the ground to 256 above;
- the mesh starts from New Vegas's own boundary wall effect (Operation Anchorage's dlcanchfxboundwall4th.nif, read
  from the game's Fallout - Meshes.bsa: BSShaderNoLightingProperty, unlit) with its collision and its texture scroll
  taken out, made additive and drawn on both sides, and a texture of F4's colour and fade baked in
  (textures\\nvws\\border\\workshopborder.dds: green, alpha kAlpha at the ground fading to 0 at the top);
- one STAT per settlement, NVWS_Border_<id>, form ID 0xF400 + n (n stable: KNOWN's order, then new ids sorted),
  model nvws\\border\\<id>.nif, origin at the circle's centre on the ground;
- GAME_DATA\\NVWorkshop\\border.txt: "<id> <form id low 24 bits> <origin z>" for the plugin (ws_border.inc), which
  places the settlement's border at its centre while free build mode is on there.

Our old records (0xF400..0xF4FF) are replaced; every other record is kept. Game-derived output: never in git.
Runs with the converter's Python (pyffi from the niftools add-on, as f4conv's run.sh sets PYTHONPATH):
  python3 tools/border_esp.py GAME_DATA [--alpha 0.55]
"""
import math
import os
import struct
import sys
import zlib
from pathlib import Path

for p in (os.environ.get("NVWS_F4CONV"), str(Path(__file__).resolve().parents[1] / "f4conv")):
    if p and p not in sys.path:
        sys.path.insert(0, p)
import nv_own  # noqa: E402
import esp  # noqa: E402  (the shared converter's plugin writer; read-only use)

BASE = 0xF400
RANGE = (0xF400, 0xF500)   # ours: replaced on every run
STAT_SRC = 0x0005F342      # JerseyBarricade01 (components_esp.py's STAT source)
KNOWN = ["wolfhorn", "drivein", "campground", "farmstead", "horowitz", "poseidon", "moleratranch", "junction15",
         "mojavedrivein", "railyard", "springmt", "eastpump"]  # form ID order: never reorder, only append
WORLD = 0x000DA726         # WastelandNV
TEMPLATE = "meshes\\dlcanch\\effects\\dlcanchfxboundwall4th.nif"
TEXTURE = "nvws\\border\\workshopborder.dds"
HEIGHT, BELOW, STEP = 256.0, 32.0, 128.0
kAlpha = 0.55              # the wall's alpha at the ground (F4: 63/255 under HDR; New Vegas has none, so higher)
COLOUR = (0, 255, 0)       # F4's vertex colour


# ---------------------------------------------------------------------------------------------------
# Terrain: LAND heights of one worldspace

def _walk(b, o, end):
    while o < end:
        t = b[o:o + 4]
        size = struct.unpack_from("<I", b, o + 4)[0]
        if t == b"GRUP":
            yield "GRUP", b[o + 8:o + 12], struct.unpack_from("<I", b, o + 12)[0], (o + 24, o + size)
            o += size
        else:
            flags, fid = struct.unpack_from("<II", b, o + 8)
            data = b[o + 24:o + 24 + size]
            if flags & 0x40000:
                data = zlib.decompress(data[4:])
            yield t.decode("latin1"), fid, flags, data
            o += 24 + size


def land_heights(path, world=WORLD):
    """{(cell x, cell y): 33x33 heights (row = y from south, col = x from west)} of one plugin's LAND in a world."""
    b = path.read_bytes()
    out = {}
    first = struct.unpack_from("<I", b, 4)[0] + 24
    masters = [v for k, v in esp.subrecords(b[24:first]) if k == "MAST"]
    nv = [m.lower() for m in masters].index(b"falloutnv.esm\0") if masters and b"falloutnv.esm\0" in [m.lower() for m in masters] else 0

    def cells(o, end, grid):
        for it in _walk(b, o, end):
            if it[0] == "GRUP":
                grid = yield from cells(it[3][0], it[3][1], grid)
            elif it[0] == "CELL":
                grid = None
                for k, v in esp.subrecords(it[3]):
                    if k == "XCLC":
                        grid = struct.unpack_from("<ii", v)
            elif it[0] == "LAND" and grid is not None:
                for k, v in esp.subrecords(it[3]):
                    if k == "VHGT":
                        yield grid, v
        return grid

    for it in _walk(b, first, len(b)):
        if it[0] == "GRUP" and it[1] == b"WRLD":
            for w in _walk(b, *it[3]):
                if w[0] == "GRUP" and w[2] == 1 and struct.unpack("<I", w[1])[0] == nv << 24 | world:
                    for grid, v in cells(w[3][0], w[3][1], None):
                        off = struct.unpack_from("<f", v)[0]
                        d = struct.unpack_from("<1089b", v, 4)
                        h, row = [], 0.0
                        for y in range(33):
                            row += d[y * 33]
                            col = row
                            line = [col]
                            for x in range(1, 33):
                                col += d[y * 33 + x]
                                line.append(col)
                            h.append([(c + off) * 8.0 for c in line])
                        out[grid] = h
    return out


class Terrain:
    def __init__(self, data_dir):
        self.h = {}  # the player's load order (NVWS_ORDER); a lab's folder without one: the masters and the two patches
        for name in nv_own.order() or ["FalloutNV.esm", "DeadMoney.esm", "HonestHearts.esm", "OldWorldBlues.esm", "LonesomeRoad.esm",
                                       "GunRunnersArsenal.esm", "YUP - Base Game + All DLC.esm", "Unofficial Patch NVSE Plus.esp"]:
            p = nv_own.root(data_dir) / name
            if p.exists():
                self.h.update(land_heights(p))

    def at(self, x, y):
        cx, cy = math.floor(x / 4096.0), math.floor(y / 4096.0)
        g = self.h.get((cx, cy))
        if g is None:
            return None
        fx, fy = (x - cx * 4096.0) / STEP, (y - cy * 4096.0) / STEP
        ix, iy = min(int(fx), 31), min(int(fy), 31)
        tx, ty = fx - ix, fy - iy
        a = g[iy][ix] * (1 - tx) + g[iy][ix + 1] * tx
        c = g[iy + 1][ix] * (1 - tx) + g[iy + 1][ix + 1] * tx
        return a * (1 - ty) + c * ty


# ---------------------------------------------------------------------------------------------------
# The settlements, the mesh, the texture

def settlements(data_dir):
    out, cur = [], None
    for line in (data_dir / "NVWorkshop" / "clutter.txt").read_text(encoding="cp1252", errors="replace").splitlines():
        if line.startswith("@settlement "):
            cur = {"id": line.split()[1]}
            out.append(cur)
        elif line.startswith("@area ") and cur is not None:
            cx, cy, r, z0, z1 = (float(v) for v in line.split()[1:6])
            cur.update(cx=cx, cy=cy, r=r, z0=z0, z1=z1)
    return [s for s in out if "r" in s]


def form_ids(ids):
    """{settlement id: low form id}: KNOWN's order first, then the others sorted (stable across reruns)."""
    order = [i for i in KNOWN] + sorted(i for i in ids if i not in KNOWN)
    return {i: BASE + order.index(i) for i in ids}


def ring(s, terrain):
    """(origin z, vertices [(x, y, z)], uvs): the wall round the @area circle, relative to its centre, as one triangle
    strip (ground, top, ground, top, ...)."""
    n = max(48, int(math.ceil(2 * math.pi * s["r"] / STEP)))
    seg = 2 * math.pi * s["r"] / n
    ground = []
    for k in range(n):
        a = 2 * math.pi * k / n
        x, y = s["cx"] + s["r"] * math.cos(a), s["cy"] + s["r"] * math.sin(a)
        z = terrain.at(x, y)
        ground.append((x, y, z))
    known = [g[2] for g in ground if g[2] is not None]
    z0 = sum(known) / len(known) if known else (s["z0"] + s["z1"]) / 2
    ground = [(x, y, z if z is not None else z0) for x, y, z in ground]
    V, UV = [], []
    for k in range(n + 1):  # the last column repeats the first, with its own U (the texture wraps); strip order
        x, y, z = ground[k % n]
        u = k * seg / HEIGHT
        V += [(x - s["cx"], y - s["cy"], z - BELOW - z0), (x - s["cx"], y - s["cy"], z + HEIGHT - z0)]
        UV += [(u, 1.0), (u, 0.0)]
    return z0, V, UV


def texture(path, alpha):
    import numpy as np
    import dds
    h, w = 128, 16
    a = np.zeros((h, w, 4), np.uint8)
    a[:, :, 0], a[:, :, 1], a[:, :, 2] = COLOUR
    # V 0 at the top (alpha 0) to 1 at the ground; the bottom 32 units sit below the ground (BELOW of HEIGHT + BELOW)
    v = np.linspace(0.0, 1.0, h)[:, None]
    a[:, :, 3] = np.clip(v * alpha * 255.0, 0, 255).astype(np.uint8)
    path.parent.mkdir(parents=True, exist_ok=True)
    dds.save(a, str(path), "DXT5")


def mesh(template_bytes, V, UV, out):
    """The wall as one triangle strip (V alternates ground, top round the ring) in the template's own NiTriStrips block,
    under its own node: only the geometry, the texture and the blend change (11 Dec: a new NiTriShape built from
    scratch loaded as New Vegas's red "missing model" marker; every New Vegas NoLighting effect is NiTriStrips)."""
    from pyffi.formats.nif import NifFormat
    import io
    d = NifFormat.Data()
    d.read(io.BytesIO(template_bytes))
    root = d.roots[0]
    # the wall's own strips: the one with the alpha and the scrolling texture (the other is the editor marker)
    strips = next(b for b in root.tree() if isinstance(b, NifFormat.NiTriStrips) and
                  any(isinstance(p, NifFormat.NiAlphaProperty) for p in b.get_properties()) and
                  any(isinstance(p, NifFormat.NiTexturingProperty) for p in b.get_properties()))
    node = next(c for c in root.children if c is not None and strips in (c.children or []))
    for p in strips.get_properties():
        if isinstance(p, NifFormat.NiTexturingProperty):
            p.controller = None  # no scroll: F4's U-scroll moves a plain white texture, which shows nothing
            p.base_texture.source.file_name = ("textures\\" + TEXTURE).encode()
        if isinstance(p, NifFormat.BSShaderNoLightingProperty):
            p.file_name = ("textures\\" + TEXTURE).encode()
            p.falloff_start_angle = p.falloff_stop_angle = 1.0
            p.falloff_start_opacity = p.falloff_stop_opacity = 1.0
        if isinstance(p, NifFormat.NiMaterialProperty):  # Anchorage's emissive is its hex wall's blue: white, so the
            p.emissive_color.r = p.emissive_color.g = p.emissive_color.b = 1.0  # texture's green is the colour
            p.alpha = 1.0
        if isinstance(p, NifFormat.NiAlphaProperty):
            p.flags = 4109  # blend, source alpha, destination one: additive, as WorkshopBorder's NiAlphaProperty
    st = NifFormat.NiStencilProperty()
    st.flags = 19840  # both sides (fnvnif's double_sided)
    st.stencil_ref = 0
    st.stencil_mask = 0xFFFFFFFF
    strips.num_properties += 1
    strips.properties.update_size()
    strips.properties[strips.num_properties - 1] = st

    data = strips.data  # keeps the template's flags: normals, vertex colours, one UV set + tangents, static
    n = len(V)
    data.num_vertices = n
    data.vertices.update_size()
    data.normals.update_size()
    data.vertex_colors.update_size()
    data.uv_sets.update_size()
    for i, v in enumerate(V):
        data.vertices[i].x, data.vertices[i].y, data.vertices[i].z = v
        h = math.hypot(v[0], v[1]) or 1.0
        data.normals[i].x, data.normals[i].y, data.normals[i].z = v[0] / h, v[1] / h, 0.0
        c = data.vertex_colors[i]  # white: the template's shader takes alpha from the vertices (Vertex_Alpha)
        c.r = c.g = c.b = c.a = 1.0
        data.uv_sets[0][i].u, data.uv_sets[0][i].v = UV[i]
    data.num_strips = 1
    data.strip_lengths.update_size()
    data.strip_lengths[0] = n
    data.has_points = True
    data.points.update_size()
    for i in range(n):
        data.points[0][i] = i
    data.num_triangles = n - 2
    data.update_center_radius()
    strips.update_tangent_space()

    # the root holds the wall's node alone (no editor marker), the node no collision; the player walks through
    node.collision_object = None
    node.num_children = 1
    node.children.update_size()
    node.children[0] = strips
    root.num_children = 1
    root.children.update_size()
    root.children[0] = node
    for x in root.extra_data_list:
        if isinstance(x, NifFormat.BSXFlags):
            x.integer_data = 0  # no animation, no Havok, no editor marker
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "wb") as f:
        d.write(f)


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
            if b[r:r + 4] == b"GRUP":  # a group inside one (DIAL children): kept with the record before it
                out[-1] = (out[-1][0], out[-1][1] + b[r:r + rs])
                r += rs
                continue
            out.append((t, b[r:r + 24 + rs]))
            r += 24 + rs
        o += size
    return out


def main():
    data = Path(sys.argv[1])
    alpha = float(sys.argv[sys.argv.index("--alpha") + 1]) if "--alpha" in sys.argv else kAlpha
    tmpl = nv_own.Data(data).read(TEMPLATE)
    terrain = Terrain(data)
    sts = settlements(data)
    ids = form_ids([s["id"] for s in sts])
    texture(data.joinpath("textures", *TEXTURE.split("\\")), alpha)
    esm = (nv_own.root(data) / "FalloutNV.esm").read_bytes()
    h, d = esp.find_record(esm, "STAT", STAT_SRC)
    mod_index = int(os.environ.get("MOD_INDEX", "01"), 16)
    new, lines = [], []
    for s in sts:
        z0, V, UV = ring(s, terrain)
        mesh(tmpl, V, UV, data / "meshes" / "nvws" / "border" / ("%s.nif" % s["id"]))
        xs, ys, zs = zip(*V)
        obnd = struct.pack("<6h", int(min(xs)) - 1, int(min(ys)) - 1, int(min(zs)) - 1,
                           int(max(xs)) + 1, int(max(ys)) + 1, int(max(zs)) + 1)
        fid = ids[s["id"]]
        new.append(("STAT", esp.clone("STAT", h, d, (mod_index << 24) | fid, "NVWS_Border_%s" % s["id"],
                                      set_subs={"MODL": esp.zstr("nvws\\border\\%s.nif" % s["id"]), "OBND": obnd})))
        lines.append("%s %06X %.1f" % (s["id"], fid, z0))
        print("border_esp: %s: %06X, %d columns, ground %.0f..%.0f (origin %.0f)" % (
            s["id"], fid, len(V) // 2 - 1, min(zs) + z0 + BELOW, max(zs) + z0 - HEIGHT, z0))
    (data / "NVWorkshop" / "border.txt").write_text(
        "# NVWorkshop settlement borders (tools/border_esp.py). Game-derived: never git.\n"
        "# <settlement id> <STAT form id, low 24 bits> <origin z>\n" + "\n".join(lines) + "\n")
    p = data / "NVWorkshop.esp"
    kept = [(t, r) for t, r in read_plugin(p.read_bytes())
            if not RANGE[0] <= (struct.unpack_from("<I", r, 12)[0] & 0xFFFFFF) < RANGE[1]]
    p.write_bytes(esp.plugin(kept + new, author="NV Workshop"))
    print("border_esp: %s: %d records kept, %d borders (STAT %06X..%06X), alpha %.2f" % (
        p, len(kept), len(new), BASE, BASE + len(new) - 1, alpha))


if __name__ == "__main__":
    main()
