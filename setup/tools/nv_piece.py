"""nv_piece.py: a New Vegas nif read for the mesh audit (mesh_audit.py), ours or the game's own: every drawn shape in
model space with its shader, material and alpha as written, and the Havok collision whatever its shape type (convex
hulls with their planes, boxes, capsules, spheres, packed and stripped triangle meshes), with each body's layer and
motion. pyffi; numpy arrays out."""
import io

import numpy as np
from pyffi.formats.nif import NifFormat as N

HAVOK = 7.0


def zs(b):
    return b.decode("latin1") if isinstance(b, bytes) else str(b)


def _m4(b):
    r, M = b.rotation, np.eye(4)
    M[:3, :3] = np.array([[r.m_11, r.m_21, r.m_31], [r.m_12, r.m_22, r.m_32], [r.m_13, r.m_23, r.m_33]]) * b.scale
    M[:3, 3] = [b.translation.x, b.translation.y, b.translation.z]
    return M


def _v3(a):
    return np.array([(v.x, v.y, v.z) for v in a], float).reshape(-1, 3)


def load(src):
    d = N.Data()
    if isinstance(src, (bytes, bytearray)):
        d.read(io.BytesIO(src))
    else:
        with open(src, "rb") as h:
            d.read(h)
    return d


def _hull(V, r, mat):
    from scipy.spatial import ConvexHull
    try:
        q = ConvexHull(V)
        return dict(kind="hull", V=V, P=np.unique(q.equations.round(5), axis=0), F=V[q.simplices], r=r, mat=mat)
    except Exception:  # noqa: BLE001  (flat)
        lo, hi = V.min(0) - 0.05, V.max(0) + 0.05
        C = np.array([(x, y, z) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])])
        q = ConvexHull(C)
        return dict(kind="hull", V=C, P=np.unique(q.equations.round(5), axis=0), F=C[q.simplices], r=r, mat=mat, flat=True)


def _collision(s, M, out, types):
    """the shape s under M (Havok units in, game units out)"""
    if s is None:
        return
    t = type(s).__name__
    types.append(t)
    A = lambda P: (np.asarray(P, float) * HAVOK) @ M[:3, :3].T + M[:3, 3]  # noqa: E731
    mat = int(getattr(s, "material", -1)) if hasattr(s, "material") else -1
    if t in ("bhkListShape", "bhkConvexListShape"):
        for x in s.sub_shapes:
            _collision(x, M, out, types)
    elif t in ("bhkTransformShape", "bhkConvexTransformShape"):
        q = s.transform  # (a Havok matrix: columns, the place in the fourth, unlike the nif's own; 25 Dec, it was read the other way
        # round: New Vegas's tablevault01 and sscratetall had their boxes at the piece's origin)
        T = np.array([[q.m_11, q.m_12, q.m_13, q.m_14 * HAVOK], [q.m_21, q.m_22, q.m_23, q.m_24 * HAVOK],
                      [q.m_31, q.m_32, q.m_33, q.m_34 * HAVOK], [0, 0, 0, 1]])
        _collision(s.shape, M @ T, out, types)
    elif t == "bhkMoppBvTreeShape":
        _collision(s.shape, M, out, types)
    elif t == "bhkConvexVerticesShape":
        out.append(_hull(A(_v3(s.vertices)), s.radius * HAVOK, mat))
        # the planes as written: a wrong one makes a hull the game feels otherwise than its corners say
        V = _v3(s.vertices)
        w = np.array([(v.x, v.y, v.z, v.w) for v in s.normals], float).reshape(-1, 4)
        out[-1]["badplanes"] = int(((V @ w[:, :3].T + w[:, 3]).max(0) > 0.02).sum()) if len(w) else 99
    elif t == "bhkBoxShape":
        d = np.array([s.dimensions.x, s.dimensions.y, s.dimensions.z])
        C = np.array([(x, y, z) for x in (-1, 1) for y in (-1, 1) for z in (-1, 1)]) * d
        out.append(_hull(A(C), 0.0, mat))
    elif t == "bhkSphereShape":
        out.append(_hull(A(np.array([(1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1)]) * 0.05),
                         s.radius * HAVOK, mat))
    elif t == "bhkCapsuleShape":
        a, b = (np.array([p.x, p.y, p.z]) for p in (s.first_point, s.second_point))
        e = np.array([(x, y, z) for x in (-.02, .02) for y in (-.02, .02) for z in (-.02, .02)])
        out.append(_hull(A(np.vstack([a + e, b + e])), s.radius * HAVOK, mat))
    elif t == "bhkPackedNiTriStripsShape":
        d = s.data
        T = np.array([(x.triangle.v_1, x.triangle.v_2, x.triangle.v_3) for x in d.triangles], int).reshape(-1, 3)
        mats = [int(x.material) for x in getattr(s, "sub_shapes", [])] or [int(x.material) for x in getattr(d, "sub_shapes", [])]
        if len(T):
            out.append(dict(kind="mesh", T=A(_v3(d.vertices))[T], r=0.0, mat=mats[0] if mats else -1))
    elif t == "bhkNiTriStripsShape":
        for d in s.strips_data:
            T = np.array(d.get_triangles(), int).reshape(-1, 3)
            if len(T):  # (its vertices are in game units)
                out.append(dict(kind="mesh", T=(_v3(d.vertices) @ M[:3, :3].T + M[:3, 3])[T], r=0.0, mat=mat))
    else:
        types[-1] = "unread:" + t


def read(src):
    d = load(src)
    root = d.roots[0]
    shapes, bodies, nodes, seqs, bsx, frn = [], [], {}, [], None, []

    def walk(b, M, path):
        nonlocal bsx, frn
        if b is None:
            return
        if isinstance(b, N.NiAVObject):
            M = M @ _m4(b)
        name = zs(getattr(b, "name", b""))
        for e in b.get_extra_datas() if isinstance(b, N.NiObjectNET) else []:
            if isinstance(e, N.BSXFlags):
                bsx = int(e.integer_data)
            if isinstance(e, N.BSFurnitureMarker):
                frn = [(int(p.position_ref_1), p.offset.x, p.offset.y, p.offset.z, int(p.orientation)) for p in e.positions]
        c = getattr(b, "controller", None)
        while c is not None:
            if isinstance(c, N.NiControllerManager):
                for q in c.controller_sequences:
                    seqs.append((zs(q.name), float(q.stop_time), q))
            c = getattr(c, "next_controller", None)
        co = getattr(b, "collision_object", None)
        if co is not None and getattr(co, "body", None) is not None and hasattr(co.body, "shape"):
            y = co.body
            T = np.eye(4)
            if isinstance(y, N.bhkRigidBodyT):
                q = y.rotation
                n2 = max(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w, 1e-9)
                x, yy, z, w = (v / np.sqrt(n2) for v in (q.x, q.y, q.z, q.w))
                T[:3, :3] = [[1 - 2 * (yy * yy + z * z), 2 * (x * yy - z * w), 2 * (x * z + yy * w)],
                             [2 * (x * yy + z * w), 1 - 2 * (x * x + z * z), 2 * (yy * z - x * w)],
                             [2 * (x * z - yy * w), 2 * (yy * z + x * w), 1 - 2 * (x * x + yy * yy)]]
                T[:3, 3] = np.array([y.translation.x, y.translation.y, y.translation.z]) * HAVOK
            types, out = [], []
            M1 = M.copy()
            M1[:3, :3] /= max(np.linalg.det(M[:3, :3]), 1e-9) ** (1 / 3)  # Havok takes no scale from the node
            _collision(y.shape, M1 @ T, out, types)
            bodies.append(dict(node=name, path=path, M=M, layer=int(y.layer), motion=int(y.motion_system),
                               quality=int(y.quality_type), flags=int(co.flags), mass=float(y.mass),
                               types=types, shapes=out, scale=float(np.linalg.det(M[:3, :3]) ** (1 / 3))))
        if isinstance(b, N.NiNode):
            nodes[name] = M
        if isinstance(b, N.NiTriBasedGeom) and b.data and b.data.num_vertices and not name.lower().startswith("editormarker"):
            shapes.append(_shape(b, M, path, name))
        for c in getattr(b, "children", []) or []:
            walk(c, M, [name] + path)
    walk(root, np.eye(4), [])
    return dict(root=type(root).__name__, shapes=shapes, bodies=bodies, nodes=nodes, seqs=seqs, bsx=bsx, frn=frn,
                blocks=sorted({type(b).__name__ for b in d.blocks}))


def _shape(b, M, path, name):
    d = b.data
    n = d.num_vertices
    R = M[:3, :3]
    V = _v3(d.vertices) @ R.T + M[:3, 3]
    s = dict(name=name, path=path, V=V, T=np.array(d.get_triangles(), int).reshape(-1, 3), flags=int(b.flags))
    unit = lambda X: X / np.maximum(np.linalg.norm(X, axis=1, keepdims=True), 1e-9)  # noqa: E731
    s["N"] = unit(_v3(d.normals) @ R.T) if d.has_normals else None
    s["UV"] = np.array([(t.u, t.v) for t in d.uv_sets[0]], float) if len(d.uv_sets) and len(d.uv_sets[0]) == n else None
    s["C"] = np.array([(c.r, c.g, c.b, c.a) for c in d.vertex_colors], float) if d.has_vertex_colors else None
    s["tan"] = unit(_v3(d.tangents) @ R.T) if len(d.tangents) == n else None
    s["bin"] = unit(_v3(d.bitangents if hasattr(d, "bitangents") else d.binormals) @ R.T) if s["tan"] is not None else None
    s["two"], s["alpha"], s["tex"], s["shader"], s["sf"] = False, None, [], "", set()
    s["emis"], s["matalpha"], s["gloss"] = (0, 0, 0), 1.0, None
    for p in b.get_properties():
        if isinstance(p, N.NiStencilProperty):
            s["two"] = ((int(p.flags) >> 10) & 3) == 3
        elif isinstance(p, N.NiAlphaProperty):
            s["alpha"] = (int(p.flags), int(p.threshold))
        elif isinstance(p, N.NiMaterialProperty):
            s["emis"] = (p.emissive_color.r, p.emissive_color.g, p.emissive_color.b)
            s["matalpha"], s["gloss"] = float(p.alpha), float(p.glossiness)
        elif isinstance(p, N.BSShaderProperty):
            s["shader"] = type(p).__name__
            s["sf"] = {a.name[3:] for a in p.shader_flags._get_filtered_attribute_list() if getattr(p.shader_flags, a.name)}
            s["sf"] |= {"2:" + a.name[4:] for a in p.shader_flags_2._get_filtered_attribute_list()
                        if getattr(p.shader_flags_2, a.name)} if hasattr(p, "shader_flags_2") and \
                hasattr(p.shader_flags_2, "_get_filtered_attribute_list") else set()
            s["shtype"] = int(p.shader_type)
            s["clamp"] = int(getattr(p, "texture_clamp_mode", 3))
            ts = getattr(p, "texture_set", None)
            if ts is not None:
                s["tex"] = [zs(t).lower().replace("/", "\\").removeprefix("data\\") for t in ts.textures]
            elif hasattr(p, "file_name"):
                s["tex"] = [zs(p.file_name).lower().replace("/", "\\").removeprefix("data\\")]
    return s
