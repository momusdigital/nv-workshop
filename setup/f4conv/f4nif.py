"""f4nif: reads the shapes of a Fallout 4 NIF (version 20.2.0.7, user 12, BS 130) into plain numpy arrays.

Uses nifgen (the NifTools generated reader, shipped with the NifTools Blender add-on; on a test machine it is in
~/limbmod/blender/scripts/addons/io_scene_niftools/dependencies). Each skinned shape is brought into the
file's model space through its bones' bind transforms: v_model = sum_i w_i * BoneWorld_i(SkinToBone_i(v)). F4 keeps
some meshes (the helmet) in a local space and others (the neck ring) in model space; both come out in model space.

A NIF transform's rotation is stored as the transpose of the matrix that maps column vectors (checked on
PA_T60_Helmet.nif: the neck ring, already in model space, maps to itself only this way).
"""
import numpy as np
from nifgen.formats.nif import NifFile


def _rot(r):
    return np.array([[r.m_11, r.m_12, r.m_13], [r.m_21, r.m_22, r.m_23], [r.m_31, r.m_32, r.m_33]], float).T


class Xf:
    """A similarity transform: x -> s * R x + t."""

    def __init__(self, R=None, t=None, s=1.0):
        self.R = np.eye(3) if R is None else R
        self.t = np.zeros(3) if t is None else np.asarray(t, float)
        self.s = float(s)

    @staticmethod
    def of(block):
        return Xf(_rot(block.rotation), list(block.translation), block.scale)

    def __matmul__(self, o):  # self after o
        return Xf(self.R @ o.R, self.s * (self.R @ o.t) + self.t, self.s * o.s)

    def apply(self, P):
        return self.s * (P @ self.R.T) + self.t

    def rotate(self, N):
        return N @ self.R.T


def _str(x):
    return x if isinstance(x, str) else str(x)


class F4Shape:
    def __init__(self):
        self.name = ""
        self.V = self.N = self.UV = None
        self.tris = None
        self.weights = {}      # bone name -> per-vertex weight array
        self.textures = []     # the BSShaderTextureSet's paths
        self.material = ""     # the shader property's name (the .BGSM path)


def read(path):
    """Returns (shapes, nodes): F4Shape list, and {node name: model-space Xf}."""
    d = NifFile.from_path(str(path))
    parents = {}
    for b in d.blocks:
        for c in (getattr(b, "children", None) or []):
            if c is not None:
                parents[id(c)] = b

    def world(b):
        x = Xf.of(b)
        p = parents.get(id(b))
        while p is not None:
            x = Xf.of(p) @ x
            p = parents.get(id(p))
        return x

    nodes = {_str(b.name): world(b) for b in d.blocks if type(b).__name__ == "NiNode"}
    shapes = []
    for b in d.blocks:
        if type(b).__name__ not in ("BSSubIndexTriShape", "BSTriShape"):
            continue
        s = F4Shape()
        s.name = _str(b.name)
        vd = b.vertex_data
        V = np.array([list(v.vertex) for v in vd], float)
        N = np.array([list(v.normal) for v in vd], float)
        s.UV = np.array([[v.uv.u, v.uv.v] for v in vd], float)
        s.tris = np.array([[t.v_1, t.v_2, t.v_3] for t in b.triangles], int)
        sk = b.skin
        if sk is not None and type(sk).__name__ == "BSSkin::Instance":
            W = np.array([list(v.bone_weights) for v in vd], float)
            I = np.array([list(v.bone_indices) for v in vd], int)
            P = np.zeros_like(V)
            NN = np.zeros_like(N)
            for i, bone in enumerate(sk.bones):
                bd = sk.data.bone_list[i]
                to_model = world(bone) @ Xf(_rot(bd.rotation), list(bd.translation), bd.scale)
                w = (W * (I == i)).sum(1)
                if w.any():
                    s.weights[_str(bone.name)] = s.weights.get(_str(bone.name), 0) + w
                P += w[:, None] * to_model.apply(V)
                NN += w[:, None] * to_model.rotate(N)
            V, N = P, NN
        else:
            x = world(b)
            V, N = x.apply(V), x.rotate(N)
        N /= np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-9)
        s.V, s.N = V, N
        sh = b.shader_property
        if sh is not None:
            s.material = _str(sh.name)
            ts = getattr(sh, "texture_set", None)
            if ts is not None:
                s.textures = [_str(t) for t in ts.textures]
        shapes.append(s)
    return shapes, nodes
