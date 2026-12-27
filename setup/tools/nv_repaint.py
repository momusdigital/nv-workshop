#!/usr/bin/env python3
"""nv_repaint.py DATA VANILLA_DATA TEXINDEX [--only EDID,...] [--dry] [--log OUT.tsv]: every converted piece still on a
Fallout 4 colour map goes onto New Vegas's own textures, Fallout 4's shape and colours kept (QUESTIONS.md 1, the
creator 20 Dec: every F4 piece stays, every piece overhaul friendly). Runs after nv_retex.py (which takes the surfaces it
has an exact match for, F4 layout kept) on the lab's Data, with pyffi and Pillow. Idempotent, like nv_retex.py.

For each shape of meshes\\nvws\\*.nif whose colour map is under textures\\nvws\\:
  1. **kept** when ../kept_textures.tsv names the piece and the texture: the reviewed list of pictures, signs, flags, mats and
     store boards (asset_check.py fails on any other). A piece of NV_SWAPS.tsv is left alone: its mesh goes;
     **laid** when New Vegas has the same cut-out under another layout (LAID: barbed wire, a net, chains, leaves);
     **cut** when it has holes New Vegas has no cut-out for: the mesh is cut along Fallout 4's mask (clip), and what is left is
     solid: a torn tent keeps its torn edge. Then, part by part where one sheet holds wood and metal (PARTS), as 2 to 4;
  2. else its material is named from the Fallout 4 texture's name (WORDS), else from its colour (brown and saturated:
     wood; otherwise metal), and it gets New Vegas's own texture set for that material (PALETTE; the first candidate
     that tiles, by its edges, and that New Vegas's meshes use), with that texture's shader, material and alpha;
  3. its UVs are laid out by the geometry (box projection: each vertex on the plane its normal faces most, at New
     Vegas's density for the texture), since F4's UVs address F4's atlas;
  4. Fallout 4's colour is kept in the vertex colours: F4's colour map, blurred, sampled at each vertex's old UV, over
     the New Vegas texture's mean colour (clipped to 1, multiplied into any vertex colours the shape had). A texture
     pack's version of the New Vegas texture then draws under F4's paint: a yellow generator stays yellow.
Cut-outs with a New Vegas match (chain link) keep their UVs, scaled to New Vegas's density, as nv_retex.py does.
The log (TSV): piece, shape, F4 texture, material or "kept: why", New Vegas texture. Game-derived output, never in git.
"""
import colorsys
import csv
import re
import sys
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage

sys.path.insert(0, str(Path(__file__).resolve().parent))
import crew  # noqa: E402
import nv_retex as rt  # noqa: E402  (NVLook, density, world_scale, the BSA reader and pyffi)

NifFormat = rt.NifFormat

# cut-outs (alpha tested) with a New Vegas tile of the same kind; any other cut-out is kept
CUTOUT = {"chainlink": "textures\\architecture\\urban\\chainlinkfence01.dds",
          "fencegrid": "textures\\architecture\\urban\\chainlinkfence01.dds",
          "shackwirefencing": "textures\\architecture\\urban\\chainlinkfence01.dds"}
# words in the F4 colour map's name -> material (first match wins; checked in this order)
WORDS = [("glass", r"glass|window|bulb|lens|lightglass"),
         ("rubber", r"tire|tyre|rubber|hose|cable"),
         ("cloth", r"cloth|canvas|rope|fabric|tarp|tent|mattress|sleepingbag|pillow|cushion|curtain|rug|blanket|sandbag"),
         ("brick", r"brick|cinder"),
         ("concrete", r"concrete|cement|stone|rock|asphalt"),
         ("rust", r"rust|corrug|roof|scrap|junk"),
         ("paintedwood", r"plywood|painted|prewarwood|fancy|dresser|kitchentable|furniture"),
         ("wood", r"wood|plank|board|crate|pallet|log|barrel|frame|picket|fence|deer|shack"),
         ("metal", r"metal|steel|iron|alum|tin|switch|box|generator|pylon|pipe|habitat|vendor|vender|cabinet|shelv|"
                   r"locker|radio|light|lamp|siren|turret|post|retail|trim|machine|engine|pump|purifier|tank")]
# material -> New Vegas candidates (base game only, so no DLC is needed), in order of preference
PALETTE = {  # several per material, dark to light: each surface takes the darkest at least as bright as F4's paint
    "wood": ["textures\\dungeons\\office\\offwood01.dds", "textures\\architecture\\wood shack\\boards.dds",
             "textures\\architecture\\urban\\farmwood01.dds"],
    "paintedwood": ["textures\\furniture\\shelveswooden01.dds", "textures\\architecture\\westside\\craftsmansiding.dds",
                    "textures\\architecture\\urban\\farmwood01.dds"],
    # 20 Dec: not textures\\clutter\\metalconsolebase02.dds, a console face (lamps, dials, switches) that tiles by its
    # edges: the creator's look at the sheets put dials on doors, counters and chairs. In its brightness band two plain
    # grey sheets instead (without them those surfaces went onto the red-painted thetops-metal02, F4's grey gone rusty)
    "metal": ["textures\\dungeons\\industrial\\metalpanelbase01.dds", "textures\\clutter\\office\\metalbox01.dds",
              "textures\\furniture\\shelvesmetal01.dds", "textures\\architecture\\strip\\nv_thetops-metal02.dds", "textures\\dungeons\\vaultruined\\vmetalr01.dds",
              "textures\\dungeons\\vault\\vmetal01.dds"],
    # 24 Dec: not corrugatedmetal01, rust with flaking yellow paint (the creator: "they look like yellow"; nv_retex.py's SHEET)
    "rust": ["textures\\dungeons\\industrial\\metalpanelbase03.dds", "textures\\architecture\\megaton\\metalpiperusted01.dds"],
    "concrete": ["textures\\dungeons\\office\\offrmconcrete01.dds", "textures\\architecture\\strip\\nv_thetops-plaster.dds"],
    "brick": ["textures\\architecture\\westside\\craftsmanbricks.dds"],
    "rubber": ["textures\\clutter\\rubberfloormat01.dds"],
    "cloth": ["textures\\architecture\\megaton\\clothdrapescrap01.dds", "textures\\architecture\\wasteland\\ghtarp.dds"],
    "glass": ["textures\\architecture\\goodsprings\\nv_storeglass.dds", "textures\\dungeons\\office\\offrmtrimglass01.dds",
              "textures\\clutter\\glasscleanfill01.dds"],
}
# what a sheet New Vegas has no counterpart for is made of, by where on the sheet a triangle lies (u0, v0, u1, v1; the first that
# holds it); None: by its own colour, as material() does
ALL = (-9e9, -9e9, 9e9, 9e9)
PARTS = {
    "workshopvendor01": [((0, .915, .68, 1.01), "metal"), (ALL, "planks")],   # the stalls: boards, and a few knobs and bars
    "workstationweaponsb01": [(ALL, None)],
    "metalceilingfan01": [((-9, .71, 9, 1.01), "planks"), (ALL, "metal")],  # the blades
    "hightechpottedplant_bark": [(ALL, "wood")],
    "habitatmetal01": [(ALL, "metal")],
    "skeleton": [(ALL, "bone")],
    "magazinerack": [(ALL, "enamel")],
    "woodfurniturefancy01": [(ALL, "fancywood")],
    "shoppingcartbloody": [(ALL, "rust")],
    "meattile01": [(ALL, "meat")],
}
PARTS.update({k: [(ALL, "tent")] for k in ("habitatcloth01", "habitatcloth02", "habitatcloth03", "habitatcloth04")})
PARTS.update({k: [(ALL, "metal")] for k in ("improvisedterminal01", "improvisedterminal02", "vrpod03", "teleporteremitter02",
                                            "meattotem02", "workstationcookingc01")})
PARTS.update({k: [(ALL, "concrete")] for k in ("hightechpottedplant_pot1_dirty", "hightechpottedplant_pot2_dirty")})
# these also on a shape without holes; the others' solid shapes go the ordinary way, as the creator has seen them
UNCUT = {"skeleton", "meattile01", "meattotem02", "magazinerack", "hightechpottedplant_bark", "hightechpottedplant_pot1_dirty", "hightechpottedplant_pot2_dirty"}
NOT_CUT = {"meattile01"}  # its alpha is how wet the meat is, but for a few specks
# materials with one New Vegas texture and one region of it: (texture, region, units a repeat); a whole tile: the region None
ONTO = {"meat": ("textures\\gore\\goreintestine.dds", (0, .16, 1, .97), 23.0),
        "bone": ("textures\\clutter\\skeleton\\skeleton.dds", (.72, .55, .97, .95), 30.0),
        "planks": ("textures\\dungeons\\office\\offwood01.dds", None, None),  # (whatever the brightness: 18 stalls, one wood; no gaps between boards)
        "fancywood": ("textures\\furniture\\shelveswooden01.dds", None, None),  # (as the sheet's solid shapes, which the creator has seen)
        "enamel": ("textures\\dungeons\\vaultruined\\vmetalr01.dds", None, None),
        "tent": ("textures\\architecture\\bittersprings\\nv_bs-refugee-tent02.dds", None, None)}


# cut-outs New Vegas has under another layout: Fallout 4's texture -> its areas: (the part of Fallout 4's sheet, New Vegas's
# texture, M, the region of that texture, once). M takes a point (u, v, 1) of Fallout 4's sheet into the region's 0..1; "once": what
# falls outside 0..1 is cut off (one leaf, one branch), else it repeats
def _box(a, tex, to):
    """the box a of Fallout 4's sheet on the box `to` of New Vegas's"""
    return a, tex, ((1 / (a[2] - a[0]), 0, -a[0] / (a[2] - a[0])), (0, 1 / (a[3] - a[1]), -a[1] / (a[3] - a[1]))), to, True


def _branch(a, base, tip, half):
    """a branch of Fallout 4's (its foot, its tip, half its width) on New Vegas's, which stands foot down in the middle"""
    d = np.subtract(tip, base)
    n = float(d @ d)
    across = np.array([-d[1], d[0]]) / np.sqrt(n) / half * .37
    along = -d / n * .976
    return a, "textures\\landscape\\trees\\nvsassafrasfrond.dds", ((*across, .5 - across @ base), (*along, .988 - along @ base)), (0, 0, 1, 1), True


def _lattice(a, u, v):
    """diamonds of u by v lines a sheet on New Vegas's wire mesh, 7 by 7 lines a sheet, square"""
    return a, "textures\\architecture\\paradisefalls\\paradisefallswiremesh01.dds", ((u / 7, v / 7, 0), (u / 7, -v / 7, 0)), (0, 0, 1, 1), False


# one wire along u, its barbs rows 972 to 1020 of 1024; New Vegas's stands along v in columns 2 to 39 of 512
_WIRE = ((-9e9, .93, 9e9, 1.01), "textures\\clutter\\pbfence\\pbfence.dds", ((0, 1.532, -1.450), (1.54, 0, 0)), (0, 0, 1, 1), False)
_CHAIN = "textures\\clutter\\lights\\nvgomorrahlampchain_d.dds"
_LINK = (.002, .16, .096, .9)  # one link of it
_CART = "textures\\clutter\\junk\\shoppingcart01.dds"
_AGAVE = "textures\\trees\\nevada_agave\\nv_nevadaagave.dds"
_FROND = "textures\\landscape\\plants\\nvfalsespireafrond.dds"
LAID = {
    "barbedwire01": [_WIRE],
    "habitatmetal01": [_WIRE],  # (what a sheet has beside these: PARTS)
    "cagemesh01": [_lattice(ALL, 11, 6)],
    "meatbag01": [_lattice((-9e9, -9e9, 9e9, .785), 28, 19.7),
                  ((-9e9, .785, 9e9, .845), _CHAIN, ((1.3, 0, 0), (0, 20.8, -16.36)), (0, 0, 1, 1), False),
                  ((-9e9, .845, 9e9, 9e9), _CHAIN, ((.98, 0, 0), (0, 15.6, -13.2)), (0, 0, 1, 1), False)],
    "workshopvendor01": [((.93, .9, 1, 1), _CHAIN, ((0, 12.05, -10.93), (27.9, 0, -26.15)), _LINK, True)],
    "workstationweaponsb01": [((0, .955, .066, 1), _CHAIN, ((19.1, 0, -.107), (0, 35.5, -34.23)), _LINK, True)],
    "shoppingcartbloody": [_box((0, .38, .795, .73), _CART, (.004, .004, .66, .4)), _box((.535, .24, .99, .487), _CART, (.01, .43, .47, .82)),
                           _box((.8, .507, 1, .775), _CART, (.01, .43, .47, .82))],
    "hightechpottedplant_leaves01": [_box(b, _AGAVE, (0, 0, .498, 1) if i % 2 else (.502, 0, 1, 1)) for i, b in enumerate(
        [(.02, .056, .12, .93), (.19, .08, .335, .985), (.393, .05, .545, .985), (.625, .056, .722, .93), (.78, .066, .928, .445), (.764, .497, .924, .955)])],
    "hightechpottedplant_leaves02": [_box((.008, .004, .545, .975), _FROND, (.005, 0, .9, 1)), _box((.536, .003, 1, .975), _FROND, (.005, 0, .9, 1))],
    "hightechpottedplant_branches01": [_branch((0, 0, .34, .48), (.305, .455), (.11, .02), .13), _branch((0, .48, .36, 1), (.167, .985), (.17, .505), .125),
                                       _branch((.44, 0, 1, .95), (.925, .92), (.61, .045), .22), _branch((.29, .17, .92, 1), (.335, .195), (.57, 1.), .18)],
}
CUT_LOOKS = sorted({*CUTOUT.values(), *(x[1] for areas in LAID.values() for x in areas)})
CLAMP = {"textures\\clutter\\pbfence\\pbfence.dds": (.002, .079), _CHAIN: (.02, .98)}  # across the strip: the sheet beside it stays out
HERE = Path(__file__).resolve().parent.parent
KEPT = {(r["piece"].lower(), r["texture"].lower().removesuffix("_d.dds")): r["reason"] for r in
        csv.DictReader((l for l in open(HERE / "kept_textures.tsv", encoding="utf-8") if not l.startswith("#")), delimiter="\t")}
SWAPPED = {l.split("\t")[1].lower() for l in open(HERE / "NV_SWAPS.tsv", encoding="utf-8") if "\t" in l and not l.startswith("#")}
LUM = np.array([0.299, 0.587, 0.114])
BLUR = 256  # F4 colour maps are sampled from a BLUR x BLUR average: the paint's colour, not its detail (32 mixed atlas regions: 20 Dec)


def dds(path):
    try:
        return np.asarray(Image.open(path).convert("RGBA"), dtype=np.float32) / 255.0
    except Exception:  # noqa: BLE001  (a format Pillow can't read: treated as no colour)
        return None


def tiles(img):
    """True when the texture's opposite edges meet (a whole tile, not an atlas): edge step vs an inner step"""
    if img is None or img.shape[0] < 16 or img.shape[1] < 16:
        return False
    rgb = img[..., :3]
    inner = np.abs(rgb[:, 1:] - rgb[:, :-1]).mean() + np.abs(rgb[1:] - rgb[:-1]).mean()
    edge = np.abs(rgb[:, 0] - rgb[:, -1]).mean() + np.abs(rgb[0] - rgb[-1]).mean()
    return edge <= 2.5 * inner + 0.02


def material(base, img):
    for m, rx in WORDS:
        if re.search(rx, base):
            return m
    if img is None:
        return "metal"
    r, g, b = img[..., :3].reshape(-1, 3).mean(0)
    h, s, v = colorsys.rgb_to_hsv(r, g, b)
    return "wood" if 15 / 360 <= h <= 50 / 360 and s > 0.25 and v < 0.85 else "metal"


class Look(rt.NVLook):
    """NVLook plus the texture's pixels: its mean colour (the tint's divisor) and whether it tiles"""

    def __init__(self, tex, nv, index, region=None, units=None, holes=False):
        super().__init__(tex, nv, index)
        self.density = units or self.density
        self.flags["sf_skinned"] = 0  # (the gore's own meshes are)
        img = None
        try:
            import io
            img = np.asarray(Image.open(io.BytesIO(nv.read(tex))).convert("RGBA"), dtype=np.float32) / 255.0
        except Exception:  # noqa: BLE001
            pass
        self.region = region
        if region is not None:
            h, w = img.shape[:2]
            img = img[int(region[1] * h):int(region[3] * h), int(region[0] * w):int(region[2] * w)]
        self.tiles = tiles(img)
        self.mean = (img[img[..., 3] > .5] if holes else img)[..., :3].reshape(-1, 3).mean(0) if img is not None else np.array([0.5, 0.5, 0.5])
        self.lum = float(self.mean @ LUM)
        self.small = None if img is None else blurred(img)[..., :3]

    def shown(self, a):
        """the mean of what the arrays show of the texture: a piece smaller than the tile shows one patch of it"""
        if self.small is None:
            return self.mean
        h, w = self.small.shape[:2]
        px = (np.mod(np.einsum("gk,nkc->ngc", GRID, a["UV"][a["T"]]), 1.0) * (w - 1, h - 1)).round().astype(int)
        area = areas(a)
        return (self.small[px[..., 1], px[..., 0]].mean(1) * area[:, None]).sum(0) / area.sum()


def holes(d, img, thr):
    """the share of the shape's own texels (its vertices and triangle centres, at its UVs) below the alpha test: an
    atlas with a fringe elsewhere is not a cut-out for the shapes that never reach it"""
    if not len(d.uv_sets) or len(d.uv_sets[0]) != d.num_vertices:
        return 1.0
    UV = np.array([[t.u, t.v] for t in d.uv_sets[0]])
    T = np.array(d.get_triangles())
    pts = np.vstack([UV] + ([UV[T].mean(axis=1)] if len(T) else []))
    h, w = img.shape[:2]
    px = np.mod(pts, 1.0) * [w - 1, h - 1]
    a = img[px[:, 1].round().astype(int), px[:, 0].round().astype(int), 3]
    return float((a < thr).mean())


def blurred(img):
    h, w = img.shape[:2]
    n = min(BLUR, w, h)
    small = Image.fromarray((img * 255).astype(np.uint8)).resize((n, n), Image.BOX)
    return np.asarray(small, dtype=np.float32) / 255.0


def vertex_normals(d):
    V = np.array([[v.x, v.y, v.z] for v in d.vertices])
    if d.has_normals and len(d.normals) == len(V):
        return V, np.array([[n.x, n.y, n.z] for n in d.normals])
    N = np.zeros_like(V)
    T = np.array(d.get_triangles())
    if len(T):
        fn = np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]])
        for k in range(3):
            np.add.at(N, T[:, k], fn)
    return V, N


def v3(a):
    return np.array([(v.x, v.y, v.z) for v in a], float).reshape(-1, 3)


def arrays(d):
    n = d.num_vertices
    return dict(V=v3(d.vertices), N=v3(d.normals) if d.has_normals else None,
                C=np.array([(c.r, c.g, c.b, c.a) for c in d.vertex_colors], float) if d.has_vertex_colors else None,
                UV=np.array([(t.u, t.v) for t in d.uv_sets[0]], float) if len(d.uv_sets) and len(d.uv_sets[0]) == n else None,
                T=np.array(d.get_triangles(), int).reshape(-1, 3))


def write(d, a):
    d.num_vertices = len(a["V"])
    d.has_vertices = True
    d.vertices.update_size()
    for q, v in zip(d.vertices, a["V"]):
        q.x, q.y, q.z = map(float, v)
    if a["N"] is not None:
        d.has_normals = True
        d.normals.update_size()
        for q, v in zip(d.normals, a["N"]):
            q.x, q.y, q.z = map(float, v)
    if a["C"] is not None:
        d.has_vertex_colors = True
        d.vertex_colors.update_size()
        for q, v in zip(d.vertex_colors, a["C"]):
            q.r, q.g, q.b, q.a = map(float, v)
    d.uv_sets.update_size()
    for q, v in zip(d.uv_sets[0], a["UV"]):
        q.u, q.v = map(float, v)
    d.set_triangles([tuple(map(int, t)) for t in a["T"]])

PLANES = {0: (1, 2), 1: (0, 2), 2: (0, 1)}


def boxed(a, scale, dens, img=None):
    """the arrays laid out by a box projection made per triangle, on the plane it faces; vertices between two planes split.
    img: Fallout 4's sheet, for a texture with boards along its u: they run the way Fallout 4's do"""
    V, T = a["V"] * scale, a["T"]
    P = [np.stack([V[:, p], -V[:, q]], 1) / dens for p, q in PLANES.values()]
    P = np.stack(P + [np.stack([x[:, 1], -x[:, 0]], 1) for x in P], 1)   # (n, plane and the same turned a quarter, 2)
    n = np.cross(V[T[:, 1]] - V[T[:, 0]], V[T[:, 2]] - V[T[:, 0]])
    ax = np.abs(n).argmax(1)
    if img is not None:
        ax += 3 * upright(a, ax, np.linalg.norm(n, axis=1), img)
    u, inv = np.unique((T * 6 + ax[:, None]).reshape(-1), return_inverse=True)
    vi, pl = u // 6, u % 6
    return dict(V=a["V"][vi], N=None if a["N"] is None else a["N"][vi], C=None if a["C"] is None else a["C"][vi],
                UV=P[vi, pl], T=inv.reshape(-1, 3))


def upright(a, ax, area, img):
    """per triangle: do Fallout 4's boards run along the second axis of the plane it faces? One answer for each connected piece and
    plane. On the sheet they run up (v) where it changes more from side to side than from top to bottom"""
    g = img[..., :3].mean(2)
    side, down = (np.asarray(Image.fromarray(np.abs(np.diff(g, axis=k, append=g.take([0], k))).astype(np.float32)).resize((32, 32), Image.BOX)) for k in (1, 0))
    px = (np.mod(a["UV"][a["T"]].mean(1), 1.0) * 31.99).astype(int)
    along = np.where((side > down)[px[:, 1], px[:, 0]][:, None], [[0., 1.]], [[1., 0.]])
    P, UV = a["V"][a["T"]], a["UV"][a["T"]]
    d1, d2 = UV[:, 1] - UV[:, 0], UV[:, 2] - UV[:, 0]
    det = d1[:, 0] * d2[:, 1] - d1[:, 1] * d2[:, 0]
    G = ((along[:, 0] * d2[:, 1] - along[:, 1] * d2[:, 0])[:, None] * (P[:, 1] - P[:, 0]) +
         (along[:, 1] * d1[:, 0] - along[:, 0] * d1[:, 1])[:, None] * (P[:, 2] - P[:, 0]))   # the boards' way in the world, times det
    G /= np.maximum(np.linalg.norm(G, axis=1, keepdims=True), 1e-9)
    i, pq = np.arange(len(G)), np.array(list(PLANES.values()))[ax]
    vote = np.where(np.abs(det) > 1e-9, area * (G[i, pq[:, 1]] ** 2 - G[i, pq[:, 0]] ** 2), 0)
    k = pieces_of(a) * 3 + ax
    return np.bincount(k, vote)[k] > 0


def corners(a):
    """per triangle its three corners: (n, 3, place + normal + colour + uv)"""
    n = len(a["V"])
    X = np.hstack([a["V"], a["N"] if a["N"] is not None else np.zeros((n, 3)), a["C"] if a["C"] is not None else np.ones((n, 4)), a["UV"]])
    return X[a["T"]]


def joined(X, like):
    """corners() undone: corners that are the same are one vertex"""
    u, inv = np.unique(np.round(X.reshape(-1, X.shape[2]), 5), axis=0, return_inverse=True)
    N = u[:, 3:6] / np.maximum(np.linalg.norm(u[:, 3:6], axis=1, keepdims=True), 1e-9)
    T = inv.reshape(-1, 3)
    T = T[(T[:, 0] != T[:, 1]) & (T[:, 1] != T[:, 2]) & (T[:, 0] != T[:, 2])]
    return dict(V=u[:, :3], N=None if like["N"] is None else N, C=None if like["C"] is None else u[:, 6:10], UV=u[:, 10:], T=T)


def clip(a, alpha, thr):
    """the arrays with every triangle cut along the edge of the alpha test (alpha: Fallout 4's, 0 to 1): what New Vegas would have
    drawn of them, as a mesh. As true to the edge as 3 times the triangles, or 3,000 of them, allow"""
    on = alpha >= thr
    if on.all():
        return a
    pad = np.pad(on, 64, mode="wrap")
    depth = (ndimage.distance_transform_edt(pad) - ndimage.distance_transform_edt(~pad))[64:-64, 64:-64]  # texels inside the edge
    for off in (1, 1.5, 2.5, 4, 6):
        b = clipped(a, on, depth, off * len(on) / 1024)
        if len(b["T"]) <= max(3 * len(a["T"]), 3000):
            break
    return b


GRID = np.array([(i, j, 6 - i - j) for i in range(7) for j in range(7 - i)]) / 6.0  # points spread over a triangle


def clipped(a, on, depth, off):
    """off: how far, in texels, the cut may lie from the edge. A triangle on the edge is halved until one straight cut does, and
    until it is small enough for GRID's points to find what is thin"""
    h, w = on.shape
    S = np.zeros((2 * h + 1, 2 * w + 1), int)
    S[1:, 1:] = np.tile(on, (2, 2)).cumsum(0).cumsum(1)
    size, X, out = np.array([w, h], float), corners(a), []
    while len(X):
        q = X[:, :, 10:] * size
        q -= np.floor(q.min(1, keepdims=True) / size) * size
        lo, hi = np.floor(q.min(1)).astype(int), np.ceil(q.max(1)).astype(int) + 1
        wide = ((hi - lo) > size).any(1)
        hi = np.minimum(hi, (2 * size).astype(int))
        n = S[hi[:, 1], hi[:, 0]] - S[lo[:, 1], hi[:, 0]] - S[hi[:, 1], lo[:, 0]] + S[lo[:, 1], lo[:, 0]]
        full, none = ~wide & (n == (hi - lo).prod(1)), ~wide & (n == 0)
        out.append(X[full])
        go = ~full & ~none
        X, q = X[go], q[go]
        side = np.linalg.norm(q - np.roll(q, -1, 1), axis=2)  # i: from corner i to the next
        at = lambda y: depth[np.floor(y[..., 1]).astype(int) % h, np.floor(y[..., 0]).astype(int) % w]
        z = at(q)
        real, line = at(np.einsum("gk,nkc->ngc", GRID, q)), z @ GRID.T
        miss = np.where((real > 0) != (line > 0), np.minimum(np.abs(real), np.abs(line)), 0).max(1)
        small = (side.max(1) <= 40 * h / 1024) & (miss <= off) | (side.max(1) <= 3)
        # small: along the line between the corners where the depth is 0
        Y, z = X[small], z[small]
        k = (z > 0).sum(1)
        out.append(Y[k == 3])
        for one in (1, 2):  # one corner in, or one out: turned so that it comes first
            m = k == one
            c = (z[m] > 0).argmax(1) if one == 1 else (z[m] <= 0).argmax(1)
            r = (c[:, None] + np.arange(3)) % 3
            t, v = np.take_along_axis(Y[m], r[..., None], 1), np.take_along_axis(z[m], r, 1)
            ab = t[:, 0] + (t[:, 1] - t[:, 0]) * (v[:, 0] / (v[:, 0] - v[:, 1]))[:, None]
            ac = t[:, 0] + (t[:, 2] - t[:, 0]) * (v[:, 0] / (v[:, 0] - v[:, 2]))[:, None]
            out += [np.stack([t[:, 0], ab, ac], 1)] if one == 1 else [np.stack([ab, t[:, 1], t[:, 2]], 1), np.stack([ab, t[:, 2], ac], 1)]
        # the rest: halved across the longest side
        X, side = X[~small], side[~small]
        r = (side.argmax(1)[:, None] + np.arange(3)) % 3
        t = np.take_along_axis(X, r[..., None], 1)
        m = (t[:, 0] + t[:, 1]) / 2
        X = np.concatenate([np.stack([t[:, 0], m, t[:, 2]], 1), np.stack([m, t[:, 1], t[:, 2]], 1)])
    return joined(np.concatenate(out), a)


def area_of(a, areas, rest=False):
    """per triangle the index of its area in LAID's or PARTS' list: the one it lies in (of two the one it is more in the middle of),
    else the nearest, or -1 (rest)"""
    c = a["UV"][a["T"]].mean(1)
    c = c - np.where(np.array([x[0][0] < -9 for x in areas]).all(), 0, np.floor(c))
    c[:, 1] -= np.floor(c[:, 1])
    key = []
    for x in areas:
        b = np.array(x[0], float)
        key.append(np.maximum(np.maximum(b[:2] - c, c - b[2:]), 0).max(1) * 1e3)
        if len(x) > 2 and x[4]:
            key[-1] += np.abs(np.c_[c, np.ones(len(c))] @ np.array(x[2]).T - .5).max(1)
    return np.where(rest & (np.min(key, 0) > 2), -1, np.argmin(key, 0))


def taken(a, mask):
    u, inv = np.unique(a["T"][mask].reshape(-1), return_inverse=True)
    return dict({k: None if a[k] is None else a[k][u] for k in ("V", "N", "C", "UV")}, T=inv.reshape(-1, 3))


def laid(a, area):
    """the arrays on New Vegas's cut-out: LAID's M, each triangle's own repeat taken off first for what is there once"""
    _where, tex, M, to, once = area
    X = corners(a)
    if once:
        X[:, :, 10:] -= np.floor(X[:, :, 10:].mean(1, keepdims=True))
    X[:, :, 10:] = np.concatenate([X[:, :, 10:], np.ones((len(X), 3, 1))], 2) @ np.array(M).T
    b = joined(X, a)
    if once:
        P = np.hstack([b["V"], b["N"] if b["N"] is not None else np.zeros_like(b["V"]), b["C"] if b["C"] is not None else np.ones((len(b["V"]), 4))])
        UV, T = b["UV"], b["T"]
        for ax in (0, 1):
            P, UV, T = rt.cut(P, UV, T, ax)
        T = T[(np.floor(UV[T].mean(1)) == 0).all(1)]
        b = taken(dict(V=P[:, :3], N=None if a["N"] is None else P[:, 3:6], C=None if a["C"] is None else P[:, 6:], T=T,
                       UV=np.array(to[:2]) + np.clip(UV, 0, 1) * np.subtract(to[2:], to[:2])), slice(None))
    if tex in CLAMP:
        ax = 1 if tex == _CHAIN else 0
        b["UV"][:, ax] = np.clip(b["UV"][:, ax], *CLAMP[tex])
    return b


def painted(img, uv):
    """Fallout 4's paint at uv. The sheet's holes don't count: their colour is nobody's"""
    n = min(BLUR, *img.shape[:2])
    small = lambda x: np.asarray(Image.fromarray((x * 255).astype(np.uint8)).resize((n, n), Image.BOX), dtype=np.float32) / 255.0
    solid = (img[..., 3] > .5).astype(np.float32)
    bl = small(img[..., :3] * solid[..., None]) / np.maximum(small(solid), 1 / 255.0)[..., None]
    px = (np.mod(uv, 1.0) * (n - 1)).round().astype(int)
    return np.clip(bl[px[:, 1], px[:, 0]], 0, 1)


def areas(a):
    P = a["V"][a["T"]]
    return np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1) + 1e-6


def tint(c, mean):
    """the vertex colours that make a texture of this mean the colours c; brighter than the texture they can't, so the hue stays"""
    ratio = c / np.maximum(mean, 0.05)
    return ratio / np.maximum(ratio.max(axis=1, keepdims=True), 1.0)


def pieces_of(a):
    """per triangle the number of the connected piece it is in (corners at one place joined)"""
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    _u, at = np.unique(np.round(a["V"], 2), axis=0, return_inverse=True)
    T = at.reshape(-1)[a["T"]]
    n = at.max() + 1
    return connected_components(coo_matrix((np.ones(2 * len(T)), (np.r_[T[:, 0], T[:, 1]], np.r_[T[:, 1], T[:, 2]])), (n, n)), False)[1][T[:, 0]]


def replaced(root, sh, cur, base, img, thr, looks, pick, log, piece, model):
    """a shape of a sheet New Vegas has no tile for, on New Vegas's textures: LAID, else cut along its mask and by PARTS. One shape
    for each texture; False when nothing is left of it. thr: the alpha test's, 0 when there is none"""
    import f4_looks  # (it imports this file)
    a = arrays(sh.data)
    if a["C"] is None:
        f4_looks.shaded(a, sh, root, model)
    scale, done = rt.world_scale(sh, root), []
    if base in LAID and thr:
        k = area_of(a, LAID[base], base in PARTS)
        for i, x in enumerate(LAID[base]):
            if (k == i).any():
                b = laid(taken(a, k == i), x)
                if x is not _WIRE:  # in Fallout 4's colour, one for all of it (its drawing is New Vegas's)
                    r = np.clip(x[0], 0, 1)
                    uv = np.stack(np.meshgrid(np.linspace(r[0], r[2], 40), np.linspace(r[1], r[3], 40)), -1).reshape(-1, 2)
                    px = (uv * np.subtract(img.shape[1::-1], 1)).astype(int)
                    t = img[px[:, 1], px[:, 0]]
                    C = b["C"] if b["C"] is not None else np.ones((len(b["V"]), 4))
                    b["C"] = np.hstack([tint(t[t[:, 3] > .5][:, :3].mean(0) * C[:, :3], looks[x[1]].mean), C[:, 3:]])
                done.append((b, looks[x[1]], "laid"))
        a = taken(a, k < 0) if (k < 0).any() else None
    if a is not None:
        before = len(a["T"])
        if thr and base not in NOT_CUT:
            a = clip(a, img[..., 3], thr)
        size = np.ptp(a["V"] * scale, axis=0).max()
        parts = PARTS.get(base) or [(ALL, material(base, None) if any(re.search(rx, base) for _m, rx in WORDS) else None)]
        k = area_of(a, parts)
        mats = np.array([x[1] or "" for x in parts], dtype=object)[k]
        if (mats == "").any():  # by the colour of each connected piece
            w = pieces_of(a)
            c = blurred(img)
            px = (np.mod(a["UV"][a["T"]].mean(1), 1.0) * (c.shape[1] - 1)).round().astype(int)
            c = c[px[:, 1], px[:, 0]]
            for j in np.unique(w[mats == ""]):
                mats[w == j] = material("", c[w == j][None])
        for m in sorted(set(mats)):
            b = taken(a, mats == m)
            # the paint of the triangles round each vertex, not of the vertex's own texel: a large face's corners are its worn edges
            at = np.einsum("gk,nkc->ngc", GRID, b["UV"][b["T"]])
            face = painted(img, at.reshape(-1, 2)).reshape(len(at), -1, 3).mean(1)
            area = areas(b)
            c, w = np.zeros((len(b["V"]), 3)), np.zeros(len(b["V"]))
            for i in range(3):
                np.add.at(c, b["T"][:, i], face * area[:, None])
                np.add.at(w, b["T"][:, i], area)
            C = b["C"] if b["C"] is not None else np.ones((len(b["V"]), 4))
            c = c / w[:, None] * C[:, :3]
            b["C"] = np.hstack([c, C[:, 3:]])  # (the paint; the tint below, once it is laid out)
            # (a tile much larger than the piece shows one patch of itself, of any colour)
            fits = [looks[m]] if m in ONTO else [lk for lk in pick.get(m, []) if lk.density < 3 * size] or pick.get(m)
            best = None
            for lk in fits:  # the darkest that comes to the paint's colour where the piece shows it, else the nearest
                x = boxed(b, scale, lk.density, img if m == "planks" else None)
                mean, w = lk.shown(x), areas(x)[:, None, None] / 3
                t = tint(x["C"][:, :3], mean)
                want = (x["C"][x["T"], :3] * w).sum((0, 1))
                off = np.abs((t[x["T"]] * mean * w).sum((0, 1)) / want - 1).max()
                if best is None or off < best:
                    best, q, look = off, dict(x, C=np.hstack([t, x["C"][:, 3:]])), lk
                if off < .1:
                    break
            done.append((q, look, "%s%s" % (m, ", cut: %d triangles, %d before" % (len(a["T"]), before) if thr else "")))
    if not done:
        return False
    parent = next((n for n in root.tree() if isinstance(n, NifFormat.NiNode) and sh in list(n.children)), None)
    one = {}  # one shape a texture
    for b, look, what in done:
        if look.tex in one:
            c = one[look.tex][0]
            b = dict({k: None if b[k] is None else np.concatenate([c[k], b[k]]) for k in ("V", "N", "C", "UV")}, T=np.concatenate([c["T"], b["T"] + len(c["V"])]))
        one[look.tex] = b, look, what
    for i, (b, look, what) in enumerate(one.values()):
        to = sh if i == 0 else twin(sh, "%s:part%d" % (rt.zs(sh.name), i))
        if i:
            parent.add_child(to)
        write(to.data, b)
        if look.region is not None:
            rt.onto_region(to.data, b["UV"], look.region)
        set_look(to, rt.lighting(to), look)
        to.data.update_center_radius()
        to.update_tangent_space(as_extra=False)
        log.append((piece, rt.zs(to.name), cur, what, look.tex))
    return True


def set_look(sh, lp, look):
    ts = lp.texture_set
    for i in range(ts.num_textures):
        ts.textures[i] = look.textures[i].encode() if i < len(look.textures) else b""
    for name, v in look.flags.items():
        setattr(lp.shader_flags, name, v)
    lp.shader_type = look.shader_type
    lp.envmap_scale = look.env_scale
    mat = rt.prop(sh, NifFormat.NiMaterialProperty)
    if mat is not None and look.mat is not None:
        mat.glossiness = look.mat[0]
        mat.specular_color.r, mat.specular_color.g, mat.specular_color.b = look.mat[1]
        mat.alpha = look.mat[2]
    ap = rt.prop(sh, NifFormat.NiAlphaProperty)
    if look.alpha is None and ap is not None and not (int(ap.flags) & 1):  # a blend the shape needs stays
        sh.remove_property(ap)
    elif look.alpha is not None:
        if ap is None:
            ap = NifFormat.NiAlphaProperty()
            sh.add_property(ap)
        ap.flags, ap.threshold = look.alpha


SOLID = 0.9  # a cut-out's triangle whose texels (a 64x64 box blur of the alpha) average over this is solid: wood
SPLIT_MIN = 0.05  # the solid share of a cut-out shape's triangles from which its solid part becomes a shape of its own


def solid_triangles(d, img):
    """per triangle: True when it samples the opaque part of an atlas that is a cut-out elsewhere (20 Dec: F4's deer
    fence holds its posts and planks on the same sheet as its wire grid; the whole shape on New Vegas's chain link
    made the posts see-through). The alpha is box-blurred so a wire grid's strands don't count as solid."""
    a = np.asarray(Image.fromarray((img[..., 3] * 255).astype(np.uint8)).resize((64, 64), Image.BOX),
                   dtype=np.float32) / 255.0
    UV = np.array([[t.u, t.v] for t in d.uv_sets[0]])
    T = np.array(d.get_triangles())
    if not len(T):
        return np.zeros(0, dtype=bool)
    pts = np.concatenate([UV[T], UV[T].mean(axis=1, keepdims=True)], axis=1)  # 3 corners and the centre
    px = (np.mod(pts, 1.0) * 63).round().astype(int)
    return a[px[..., 1], px[..., 0]].mean(axis=1) > SOLID


def copy_block(src):
    """a new block of src's class with src's attributes (pyffi's own deepcopy sets bit fields, which have no setter);
    references to other blocks are shared, as in pyffi's copy"""
    dst = src.__class__()
    for a in src._get_filtered_attribute_list():
        v = getattr(dst, a.name)
        if hasattr(v, "deepcopy"):
            if hasattr(v, "update_size"):
                v.update_size()
            v.deepcopy(getattr(src, a.name))
        else:
            setattr(dst, a.name, getattr(src, a.name))
    return dst


def split_off(root, sh, mask):
    """a copy of shape sh holding the triangles in mask (sh keeps the rest), with its own lighting, texture set and
    material, under the same parent; returns the copy, or None when sh has no parent node here"""
    parent = next((n for n in root.tree() if isinstance(n, NifFormat.NiNode) and sh in list(n.children)), None)
    if parent is None:
        return None
    T = sh.data.get_triangles()
    new = twin(sh, rt.zs(sh.name) + ":solid")
    new.data.set_triangles([t for t, m in zip(T, mask) if m])
    sh.data.set_triangles([t for t, m in zip(T, mask) if not m])
    parent.add_child(new)
    return new


def twin(sh, name):
    """a copy of a shape with its own data and its own of what set_look and the tint change"""
    new = copy_block(sh)
    new.data = copy_block(sh.data)
    new.name = name.encode()
    for i, pr in enumerate(new.properties):
        if isinstance(pr, (NifFormat.BSShaderPPLightingProperty, NifFormat.NiMaterialProperty, NifFormat.NiAlphaProperty)):
            c = copy_block(pr)
            if isinstance(pr, NifFormat.BSShaderPPLightingProperty) and pr.texture_set:
                c.texture_set = copy_block(pr.texture_set)
            new.properties[i] = c
    return new


def repaint(path, data_dir, looks, pick, log, piece, dry, model):
    piece = piece.lower()
    data = NifFormat.Data()
    with open(path, "rb") as f:
        data.read(f)
    changed = 0
    for root in data.roots:
        queue = list(rt.geom_shapes(type("D", (), {"roots": [root]})()))
        solid_part = set()  # ids of shapes split off a cut-out: painted as their material, not as the cut-out
        while queue:
            sh = queue.pop(0)
            lp = rt.lighting(sh)
            if not lp or not lp.texture_set:
                continue
            cur = rt.zs(lp.texture_set.textures[0]).lower().replace("/", "\\")
            if "\\nvws\\" not in cur:
                continue
            base = cur.rsplit("\\", 1)[-1].removesuffix(".dds").removesuffix("_d")
            ap = rt.prop(sh, NifFormat.NiAlphaProperty)
            img = dds(data_dir / cur.replace("\\", "/"))
            # a cut-out: alpha tested AND its colour map has holes (F4 sets the test on many solid pieces)
            cut = id(sh) not in solid_part and ap is not None and bool(int(ap.flags) & 0x200) and img is not None and \
                holes(sh.data, img, max(int(ap.threshold), 1) / 255.0) > 0.03
            if (piece, base) in KEPT:
                log.append((piece, rt.zs(sh.name), cur, "kept: %s" % KEPT[piece, base], ""))
                continue
            d = sh.data
            if not len(d.uv_sets) or len(d.uv_sets[0]) != d.num_vertices:
                log.append((piece, rt.zs(sh.name), cur, "kept: no UVs", ""))
                continue
            tex = next((t for k, t in CUTOUT.items() if k in base), None)
            if img is not None and tex is None and (cut or base in UNCUT):
                thr = max(int(ap.threshold), 1) / 255.0 if ap is not None and int(ap.flags) & 0x200 else 0
                if not replaced(root, sh, cur, base, img, thr, looks, pick, log, piece, model):
                    raise ValueError("%s: nothing left of %s" % (rt.zs(sh.name), cur))
                changed += 1
                continue
            if cut:
                look = looks[tex]
                # the opaque part of the atlas (posts, planks) its own shape, painted as its material (below, next)
                mask = solid_triangles(d, img)
                if SPLIT_MIN <= mask.mean() < 1.0:
                    part = split_off(root, sh, mask)
                    if part is not None:
                        solid_part.add(id(part))
                        queue.insert(0, part)
                        log.append((piece, rt.zs(sh.name), cur, "split: %d of %d triangles solid" % (mask.sum(), len(mask)), ""))
                d0 = rt.density(sh)
                if d0:
                    k = d0 / look.density
                    for t in d.uv_sets[0]:
                        t.u, t.v = t.u * k, t.v * k
                set_look(sh, lp, look)
                sh.update_tangent_space(as_extra=False)
                changed += 1
                log.append((piece, rt.zs(sh.name), cur, "cut-out", tex))
                continue
            m = material(base, img)
            if not pick.get(m):
                log.append((piece, rt.zs(sh.name), cur, "kept: no New Vegas %s tile" % m, ""))
                continue
            uv0 = np.array([[t.u, t.v] for t in d.uv_sets[0]])
            c = None
            if img is not None:
                bl = blurred(img)
                px = (np.mod(uv0, 1.0) * (bl.shape[1] - 1, bl.shape[0] - 1)).round().astype(int)
                c = bl[px[:, 1], px[:, 0], :3]
            want = float((c @ LUM).mean()) if c is not None else 0.0
            look = next((lk for lk in pick[m] if lk.lum >= want), pick[m][-1])  # pick[m]: dark to light
            tex = look.tex
            scale = rt.world_scale(sh, root)
            V, N = vertex_normals(d)
            V = V * scale
            ax = np.argmax(np.abs(N), axis=1)
            plane = {0: (1, 2), 1: (0, 2), 2: (0, 1)}
            for i, t in enumerate(d.uv_sets[0]):
                a, b = plane[int(ax[i])]
                t.u, t.v = float(V[i, a] / look.density), float(-V[i, b] / look.density)
            # F4's paint into the vertex colours
            if c is not None:
                # the hue of F4's paint over the texture's, at most as bright as the texture (vertex colours only
                # darken): ratio scaled so its largest channel is 1, times how much darker F4's paint is (if it is)
                ratio = c / np.maximum(look.mean, 0.05)
                hue = ratio / np.maximum(ratio.max(axis=1, keepdims=True), 1e-6)
                dark = np.clip((c @ LUM) / max(look.lum, 0.05), 0.0, 1.0)[:, None]
                tint = np.clip(hue * dark, 0.0, 1.0)
                old = None
                if d.has_vertex_colors and len(d.vertex_colors) == d.num_vertices:
                    old = np.array([[q.r, q.g, q.b, q.a] for q in d.vertex_colors])
                d.has_vertex_colors = True
                d.vertex_colors.update_size()
                for i, q in enumerate(d.vertex_colors):
                    r, g, b = tint[i] * (old[i, :3] if old is not None else 1.0)
                    q.r, q.g, q.b = float(r), float(g), float(b)
                    q.a = float(old[i, 3]) if old is not None else 1.0
            set_look(sh, lp, look)
            sh.update_tangent_space(as_extra=False)
            changed += 1
            log.append((piece, rt.zs(sh.name), cur, m, tex))
    if changed and not dry:
        with open(path, "wb") as f:
            data.write(f)
    return changed


_ARGS = None


def _init(*args):
    global _ARGS
    _ARGS = args


def _init_look(van_dir, index):
    _init(rt.nv_own.Data(van_dir), index)  # (its own open files: processes that share one read each other's places)


def _look(args):
    nv, index = _ARGS
    return Look(args[0], nv, index, *args[1:])


def one(path):
    """a worker's piece: (changed shapes, its log rows, an error)"""
    data_dir, looks, pick, dry, models = _ARGS
    log = []
    try:
        return repaint(path, data_dir, looks, pick, log, path.stem, dry, models.get(path.stem.lower())), log, None
    except Exception as e:  # noqa: BLE001
        return 0, log, "%s: %s" % (path.name, e)


def main():
    a = sys.argv[1:]
    data_dir, van_dir, index_path = Path(a[0]), a[1], a[2]
    only = set(a[a.index("--only") + 1].lower().split(",")) if "--only" in a else None
    dry = "--dry" in a
    out_log = a[a.index("--log") + 1] if "--log" in a else None
    index = {}
    for line in open(index_path):
        m, ts = line.rstrip("\n").split("\t")
        index[m] = set(ts.split(",")) if ts else set()
    jobs = int(a[a.index("--jobs") + 1]) if "--jobs" in a else 1
    pick = {}
    want = {tex: (tex, None, None, tex in CUT_LOOKS) for tex in [t for c in PALETTE.values() for t in c] + CUT_LOOKS}
    want.update({m: (*x, False) for m, x in ONTO.items()})
    with crew.pool(jobs, _init_look, (van_dir, index), crew.FORK) as workers:
        looks = dict(zip(want, workers.map(_look, want.values(), 1)))
    for m, cands in PALETTE.items():
        for tex in cands:
            lk = looks[tex]
            if lk.tiles:
                pick.setdefault(m, []).append(lk)
            else:
                print("  %s: not a whole tile (an atlas): left out" % tex)
        pick[m] = sorted(pick.get(m, []), key=lambda lk: lk.lum)
        print("%s: %s" % (m, ", ".join("%s (%.2f, %.0f units)" % (lk.tex.rsplit("\\", 1)[-1], lk.lum, lk.density)
                                       for lk in pick[m]) or "none: those surfaces are kept"), flush=True)
    head, *rows = [l.split("\t") for l in (data_dir / "NVWorkshop/pieces.tsv").read_text(encoding="utf-8", errors="replace").splitlines()]
    models = {r[head.index("edid")].lower(): r[head.index("model")] for r in rows}
    with crew.pool(jobs, _init, (data_dir, looks, pick, dry, models), crew.FORK) as workers:
        got = workers.map(one, [p for p in rt.pieces(data_dir, only) if p.stem.lower() not in SWAPPED], 4)
    log, bad = [r for _n, rows, _e in got for r in rows], [e for _n, _rows, e in got if e]
    pieces = sum(n > 0 for n, _rows, _e in got)
    kinds = {}
    for r in log:
        k = r[3].split(":")[0]
        kinds[k] = kinds.get(k, 0) + 1
    print("nv_repaint: %d shapes repainted in %d pieces; by kind %s%s"
          % (sum(1 for r in log if not r[3].startswith(("kept", "split"))), pieces, kinds, " (dry run)" if dry else ""))
    if out_log:
        with open(out_log, "w") as f:
            f.write("piece\tshape\tf4_texture\tmaterial\tnv_texture\n")
            for r in log:
                f.write("\t".join(r) + "\n")
    if bad:
        sys.exit("nv_repaint: " + "; ".join(bad))


if __name__ == "__main__":
    main()
