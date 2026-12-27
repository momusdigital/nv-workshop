"""f4_piece.py: a Fallout 4 piece read for the mesh audit (mesh_audit.py), apart from the converter on purpose: every
shape of the nif with its place, flags, material (BGSM and BGEM read whole), the nodes, controllers and connect points,
and the Havok collision (f4_havok.py). Nothing is left out here; what the converter leaves out is the audit's question.
Reads the player's own Fallout 4 archives (read only) through f4conv; its cache is game data: never in git."""
import os
import pickle
import struct
import tempfile
from pathlib import Path

import numpy as np

# piece -> the shapes of another state, drawn over the resting one (Fallout 4 shows them by animation)
STATE = {"nvwsworkshoptrapelectricalarc01": {
    "FuseBurned01:0": "the burnt fuse, shown once the trap has fired", "TrapBase002:0": "the burnt body, the same",
    "TrapSurfecEffectMesh:0": "the arcs over an armed one"}}

_f4 = None


def f4():
    global _f4
    if _f4 is None or _f4[0] != os.getpid():  # one set of file handles per process
        from nv_own import F4Data
        _f4 = (os.getpid(), F4Data(os.environ.get("F4DATA", str(Path.home() / "f4c/game/Data"))))
    return _f4[1]


class _R:
    def __init__(self, b, o=0):
        self.b, self.o = b, o

    def u8(self):
        self.o += 1
        return self.b[self.o - 1]

    def f(self, n=1):
        v = struct.unpack_from("<%df" % n, self.b, self.o)
        self.o += 4 * n
        return v[0] if n == 1 else v

    def u32(self):
        self.o += 4
        return struct.unpack_from("<I", self.b, self.o - 4)[0]

    def s(self):
        n = self.u32()
        self.o += n
        return self.b[self.o - n:self.o].split(b"\0")[0].decode("cp1252")


def material(path):
    """a BGSM or BGEM as a dict (None: not found)"""
    p = (path or "").replace("/", "\\")
    if not p.lower().endswith((".bgsm", ".bgem")):
        return None
    try:
        b = f4().read("Materials\\" + (p.split("aterials\\", 1)[-1]))
    except Exception:  # noqa: BLE001
        return None
    r = _R(b, 4)
    m = dict(kind=b[:4].decode("latin1"), ver=r.u32(), tile=r.u32())
    m["uvo"], m["uvs"], m["alpha"] = r.f(2), r.f(2), r.f()
    m["blend"], m["src"], m["dst"] = r.u8(), r.u32(), r.u32()
    m["ref"], m["test"] = r.u8(), r.u8()
    for k in ("zwrite", "ztest", "ssr", "wetssr", "decal", "two", "decalnofade", "nonocc", "refraction", "reffall"):
        m[k] = r.u8()
    r.f()
    try:
        if m["ver"] < 10:
            m["env"], m["envscale"] = r.u8(), r.f()
        else:
            r.u8()
        m["pal"] = r.u8()
        if m["ver"] >= 6:
            r.u8()
        if m["kind"] == "BGSM":
            m["tex"] = dict(zip(("diffuse", "normal", "specular", "palette", "envmap", "glow", "inner", "wrinkles",
                                 "displacement"), [r.s() for _ in range(9)]))
            r.u8()
            r.u8(), r.f(2), r.u8(), r.f(), r.u8(), r.f(3), r.f(3), r.f(6)
            m["root"], _, m["emit"] = r.s(), r.u8(), r.u8()
            m["emitcol"] = r.f(3) if m["emit"] else (0.0, 0.0, 0.0)
            m["emitmult"] = r.f()
            for k in ("msn", "extemit", "backl", "recvsh", "hidesecret", "castsh", "dissolve", "shmask", "glowmap"):
                m[k] = r.u8()
        else:
            m["tex"] = dict(zip(("diffuse", "palette", "envmap", "normal", "envmask"), [r.s() for _ in range(5)]))
            for k in ("blood", "efflight", "falloff", "falloffcol", "palalpha", "soft"):
                m[k] = r.u8()
            m["basecol"], m["basescale"] = r.f(3), r.f()
    except (struct.error, IndexError, UnicodeDecodeError):
        m["short"] = True
    return m


def _rot(r):
    return np.array([[r.m_11, r.m_12, r.m_13], [r.m_21, r.m_22, r.m_23], [r.m_31, r.m_32, r.m_33]], float).T


def _m4(b):
    M = np.eye(4)
    M[:3, :3] = _rot(b.rotation) * float(b.scale)
    M[:3, 3] = list(b.translation)
    return M


def read(model):
    """dict(shapes, nodes, conns, blocks, seqs, colbytes) of an F4 nif, everything in model space"""
    from nifgen.formats.nif import NifFile
    raw = f4().read("Meshes\\" + model)
    tmp = Path("/dev/shm" if Path("/dev/shm").is_dir() else tempfile.gettempdir()) / ("nvws_f4piece_%d.nif" % os.getpid())
    tmp.write_bytes(raw)
    d = NifFile.from_path(str(tmp))
    tmp.unlink()
    par = {}
    for b in d.blocks:
        for c in (getattr(b, "children", None) or []):
            if c is not None:
                par.setdefault(id(c), b)

    def chain(b):
        out = [b]
        while id(out[-1]) in par:
            out.append(par[id(out[-1])])
        return out

    def world(b):
        M = np.eye(4)
        for x in chain(b):
            M = _m4(x) @ M
        return M
    kind = lambda b: type(b).__name__  # noqa: E731
    nodes = {}
    for b in d.blocks:
        if kind(b) in ("NiNode", "BSFadeNode", "BSValueNode", "NiSwitchNode", "NiBillboardNode", "BSOrderedNode",
                       "BSLeafAnimNode", "BSDamageStage", "BSBlastNode", "NiPointLight"):
            nodes[str(b.name)] = dict(kind=kind(b), M=world(b), flags=int(b.flags), value=int(getattr(b, "value", 0) or 0),
                                      up=str(par[id(b)].name) if id(b) in par else "")
    shapes = []
    for b in d.blocks:
        if kind(b) not in ("BSTriShape", "BSMeshLODTriShape", "BSSubIndexTriShape", "BSDynamicTriShape"):
            continue
        ch = chain(b)
        s = dict(name=str(b.name), kind=kind(b), path=[str(x.name) for x in ch[1:]], ntri=int(b.num_triangles),
                 kinds=[kind(x) for x in ch[1:]], hidden=[str(x.name) for x in ch if int(x.flags) & 1], V=None)
        s["vis"] = any(kind(c) == "NiVisController" for x in ch for c in _ctrls(x))
        s["switch"] = next(([str(c.name) if c is not None else "" for c in x.children].index(str(ch[i].name))
                            for i, x in enumerate(ch[1:]) if kind(x) == "NiSwitchNode"), None)
        vd = b.vertex_data
        if vd is not None and len(vd):
            V = np.array([list(v.vertex) for v in vd], float)
            has = str(b.vertex_desc)
            N = np.array([list(v.normal) for v in vd], float) if "normals" in has else np.zeros_like(V)
            s["UV"] = np.array([[v.uv.u, v.uv.v] for v in vd], float) if "u_vs" in has else np.zeros((len(V), 2))
            s["C"] = np.array([[c.r, c.g, c.b, c.a] for c in (v.vertex_colors for v in vd)], float) \
                if "vertex_colors" in has else None
            if s["C"] is not None and s["C"].max() > 1.5:
                s["C"] = s["C"] / 255.0
            s["T"] = np.array([[t.v_1, t.v_2, t.v_3] for t in b.triangles], int).reshape(-1, 3)
            sk = b.skin
            if sk is not None and kind(sk) == "BSSkin::Instance":
                W = np.array([list(v.bone_weights) for v in vd], float)
                ix = np.array([list(v.bone_indices) for v in vd], int)
                P, Q = np.zeros_like(V), np.zeros_like(N)
                s["bones"] = {}
                for i, bone in enumerate(sk.bones):
                    bd = sk.data.bone_list[i]
                    B = np.eye(4)
                    B[:3, :3], B[:3, 3] = _rot(bd.rotation) * float(bd.scale), list(bd.translation)
                    M = world(bone) @ B
                    w = (W * (ix == i)).sum(1)
                    s["bones"][str(bone.name)] = w
                    P += w[:, None] * (V @ M[:3, :3].T + M[:3, 3])
                    Q += w[:, None] * (N @ M[:3, :3].T)
                V, N = P, Q
            else:
                M = world(b)
                V, N = V @ M[:3, :3].T + M[:3, 3], N @ M[:3, :3].T
            s["V"], s["N"] = V, N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
        sp = b.shader_property
        s["shader"] = kind(sp) if sp is not None else ""
        s["mat"] = str(sp.name) if sp is not None else ""
        s["tex"] = []
        s["two"] = False
        s["shctl"] = [kind(c) for c in _ctrls(sp)] if sp is not None else []
        if sp is not None:
            f2 = str(sp.shader_flags_2)
            s["two"], s["vcflag"] = "double_sided" in f2, "vertex_colors" in f2
            s["own_emit"] = "own_emit" in str(sp.shader_flags_1)
            s["glowflag"] = "glow_map" in f2
            s["clamp"] = str(sp.texture_clamp_mode)
            ts = getattr(sp, "texture_set", None)
            if ts is not None:
                s["tex"] = [str(t) for t in ts.textures]
            elif hasattr(sp, "source_texture"):
                s["tex"] = [str(sp.source_texture)]
                c = sp.base_color
                s["basecol"] = (float(c.r), float(c.g), float(c.b), float(c.a), float(sp.base_color_scale))
        ap = b.alpha_property
        s["alpha"] = (int(ap.flags), int(ap.threshold)) if ap is not None else None
        s["bgsm"] = material(s["mat"])
        shapes.append(s)
    conns = []
    for b in d.blocks:
        if kind(b).startswith("BSConnectPoint") and "Parent" in kind(b):
            for c in b.connect_points:
                conns.append((str(c.name), str(c.parent), list(map(float, c.translation))))
    seqs = [(str(b.name), float(b.stop_time), sorted({str(c.node_name) for c in b.controlled_blocks}),
             sorted({str(c.controller_type) for c in b.controlled_blocks}))
            for b in d.blocks if kind(b) == "NiControllerSequence"]
    col = [dict(node=str(b.target.name) if b.target is not None else "", M=world(b.target) if b.target is not None else np.eye(4),
                body=int(b.body_id), sys=next((i for i, x in enumerate(d.blocks) if x is b.data), -1))
           for b in d.blocks if kind(b) == "bhkNPCollisionObject"]
    hk = {}
    for i, b in enumerate(d.blocks):
        if kind(b) == "bhkPhysicsSystem":
            bd = b.binary_data if isinstance(b.binary_data, bytes) else b.binary_data.data
            hk[i] = bytes(bd)
    return dict(shapes=shapes, nodes=nodes, conns=conns, seqs=seqs, col=col, hk=hk,
                blocks=sorted({kind(b) for b in d.blocks}))


def _ctrls(b):
    out, c = [], getattr(b, "controller", None)
    while c is not None and len(out) < 50:
        out.append(c)
        c = getattr(c, "next_controller", None)
    return out


def cached(model, cache):
    p = Path(cache) / (model.lower().replace("\\", "_").replace("/", "_") + ".pkl")
    try:
        return pickle.loads(p.read_bytes())
    except Exception:  # noqa: BLE001  (not there, or left empty by a PC that lost its power)
        pass
    r = read(model)
    p.parent.mkdir(parents=True, exist_ok=True)
    t = p.with_suffix(".tmp%d" % os.getpid())
    t.write_bytes(pickle.dumps(r))
    t.replace(p)
    return r
