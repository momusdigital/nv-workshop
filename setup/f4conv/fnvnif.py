"""fnvnif: writes New Vegas skinned armor NIFs (20.2.0.7, user 11, BS 34) with pyffi.

The skeleton, the root and the shader setup are taken from a template: a New Vegas armor NIF from the player's own
game for the same body part (for a helmet, a power armor helmet). Its shapes are dropped and each converted part is
added as a NiTriShape with a BSDismemberSkinInstance on the template's bones, bound at their template positions.
"""
from pyffi.formats.nif import NifFormat


def _name(b):
    n = b.name
    return n.decode("cp1252") if isinstance(n, bytes) else str(n)


def load(template):
    d = NifFormat.Data()
    with open(template, "rb") as f:
        d.read(f)
    d._f4pa_path = template
    return d


def template_info(d):
    """(root, {bone name: NiNode}, the largest skinned shape). Kept on d, so it outlives drop_shapes."""
    if getattr(d, "_f4pa_info", None):
        return d._f4pa_info
    root = d.roots[0]
    nodes, shape = {}, None
    for b in root.tree():
        if isinstance(b, NifFormat.NiNode):
            nodes[_name(b)] = b
        if isinstance(b, NifFormat.NiTriShape) and b.skin_instance and (
                shape is None or b.data.num_vertices > shape.data.num_vertices):
            shape = b
    if shape is None:  # a static item (no skin): its largest shape of any kind
        for b in root.tree():
            if isinstance(b, NifFormat.NiTriBasedGeom) and (
                    shape is None or b.data.num_vertices > shape.data.num_vertices):
                shape = b
    d._f4pa_info = (root, nodes, shape)
    return d._f4pa_info


def bone_world(node, root):
    """The bone's model-space position."""
    m = node.get_transform(root)
    t = m.get_translation()
    return (t.x, t.y, t.z)


def _tri_shape(part, tshape):
    """A NiTriShape (no properties, no skin) holding part's geometry."""
    shape = NifFormat.NiTriShape()
    shape.name = part["name"].encode()
    shape.flags = tshape.flags
    shape.rotation.set_identity()
    shape.scale = 1.0

    data = NifFormat.NiTriShapeData()
    n, m = len(part["V"]), len(part["tris"])
    data.num_vertices = n
    data.has_vertices = True
    data.vertices.update_size()
    data.has_normals = True
    data.normals.update_size()
    for i in range(n):
        v, nn = data.vertices[i], data.normals[i]
        v.x, v.y, v.z = (float(c) for c in part["V"][i])
        nn.x, nn.y, nn.z = (float(c) for c in part["N"][i])
    data.bs_num_uv_sets = 4097  # one UV set + tangent space
    data.uv_sets.update_size()
    for i in range(n):
        data.uv_sets[0][i].u, data.uv_sets[0][i].v = float(part["UV"][i][0]), float(part["UV"][i][1])
    data.consistency_flags = tshape.data.consistency_flags
    data.num_triangles = m
    data.num_triangle_points = 3 * m
    data.has_triangles = True
    data.triangles.update_size()
    for j in range(m):
        t = data.triangles[j]
        t.v_1, t.v_2, t.v_3 = (int(c) for c in part["tris"][j])
    data.update_center_radius()
    shape.data = data
    return shape


def _properties(d, part, skinned=True):
    """The template's lighting property and material (fresh blocks from another read of the template; pyffi cannot
    deep-copy these), with part's textures."""
    out = []
    fresh = template_info(load(d._f4pa_path))[2]
    for p in list(fresh.get_properties()):
        if isinstance(p, NifFormat.BSShaderPPLightingProperty):
            ts = p.texture_set
            for k in range(ts.num_textures):
                ts.textures[k] = part["textures"][k].encode() if k < len(part["textures"]) else b""
            if not skinned:
                p.shader_flags.sf_skinned = 0
        if isinstance(p, NifFormat.NiMaterialProperty) and "glossiness" in part:
            p.glossiness = float(part["glossiness"])
        if isinstance(p, NifFormat.NiAlphaProperty) and not part.get("alpha"):
            continue
        out.append(p)
    if part.get("double_sided"):
        st = NifFormat.NiStencilProperty()
        st.flags = 19840  # draw both sides (mesh/hatch.py DOUBLE_SIDED), stencil off
        st.stencil_ref = 0
        st.stencil_mask = 0xFFFFFFFF
        out.append(st)
    return out


def rigid_model(d, root_name, hinge_name, parts):
    """A model for JIP AttachModel: root (culled) > hinge node > one unskinned shape per part (geometry already in
    the space of the bone it will hang on), the template's shaders. Returns a NifFormat.Data."""
    _root, _nodes, tshape = template_info(d)
    root = NifFormat.NiNode()
    root.name = root_name.encode()
    root.flags = 14 | 1  # starts culled; the plugin shows it while open
    hinge = NifFormat.NiNode()
    hinge.name = hinge_name.encode()
    hinge.flags = 14
    for k in (root, hinge):
        k.rotation.set_identity()
        k.scale = 1.0
    root.add_child(hinge)
    for part in parts:
        shape = _tri_shape(part, tshape)
        shape.flags = 14
        for p in _properties(d, part, skinned=False):
            shape.add_property(p)
        shape.update_tangent_space(as_extra=False)
        hinge.add_child(shape)
    out = NifFormat.Data(version=d.version, user_version=d.user_version, user_version_2=d.user_version_2)
    out.roots = [root]
    return out


def add_part(d, part):
    """part: dict name, V (n,3), N (n,3), UV (n,2), tris (m,3), weights {fnv bone: (n,) weights},
    textures [diffuse, normal], glossiness, alpha (bool), double_sided (bool)."""
    root, nodes, tshape = template_info(d)
    shape = _tri_shape(part, tshape)
    # shader: the template's, with this part's textures
    for p in _properties(d, part):
        shape.add_property(p)

    root.add_child(shape)  # (binding walks from the shape up to the root)
    if part.get("weights") is None:  # a static item: no skin
        shape.update_tangent_space(as_extra=False)
        return shape
    skin = NifFormat.BSDismemberSkinInstance()
    skin.data = NifFormat.NiSkinData()
    skin.data.has_vertex_weights = 1
    skin.skeleton_root = root
    shape.skin_instance = skin
    for bone, w in part["weights"].items():
        vw = {i: float(x) for i, x in enumerate(w) if x > 1e-4}
        if vw:
            shape.add_bone(nodes[bone], vw)
    shape.update_bind_position()
    bone_spheres(shape, part["V"], part["weights"], [b for b, w in part["weights"].items() if (w > 1e-4).any()])
    if part.get("parts") is not None:
        partmap = [int(x) for x in part["parts"]]
    else:
        body = tshape.skin_instance.partitions[0].body_part if tshape.skin_instance.num_partitions else 0
        partmap = [body] * m
    shape.update_skin_partition(maxbonesperpartition=18, maxbonespervertex=4, stripify=False,
                                trianglepartmap=partmap)
    for p in skin.partitions:  # as the game's own armor sets them (with neither, the shape is not drawn)
        p.part_flag.pf_editor_visible = 1
        p.part_flag.pf_start_net_boneset = 1
    shape.update_tangent_space(as_extra=False)
    return shape


def bone_spheres(shape, V, weights, bones):
    """Each bone's bounding sphere in its own space (NiSkinData bone data): the engine culls a skinned shape by these.
    pyffi leaves them at zero, and a helmet (one bone, a zero sphere) was never drawn (6 Dec)."""
    import numpy as np
    sd = shape.skin_instance.data
    for i, bd in enumerate(sd.bone_list):
        name = _name(shape.skin_instance.bones[i])
        w = weights.get(name)
        idx = np.nonzero(w > 1e-4)[0] if w is not None else np.arange(len(V))
        if not len(idx):
            idx = np.arange(len(V))
        m = bd.get_transform()  # geometry -> bone space (pyffi matrices take row vectors; checked against the game's
        # own T-51b helmet: this reproduces its spheres, the skin transform must not be applied again)
        M = np.array(m.as_list())
        P = np.c_[np.asarray(V)[idx], np.ones(len(idx))] @ M
        lo, hi = P[:, :3].min(0), P[:, :3].max(0)
        c = (lo + hi) / 2
        bd.bounding_sphere_offset.x, bd.bounding_sphere_offset.y, bd.bounding_sphere_offset.z = (float(x) for x in c)
        bd.bounding_sphere_radius = float(np.linalg.norm(P[:, :3] - c, axis=1).max())


def drop_shapes(d, deep=False):
    """The template's shapes under the root (deep: under any node)."""
    template_info(d)
    for n in (d.roots[0].tree() if deep else [d.roots[0]]):
        if isinstance(n, NifFormat.NiNode):
            for c in list(n.children):
                if isinstance(c, NifFormat.NiTriBasedGeom):
                    n.remove_child(c)


HAVOK = 7.0  # New Vegas game units per Havok unit


def box_collision(d, lo, hi):
    """Refits the template's convex collision to the box lo..hi (model space): 8 corners, 6 planes."""
    for b in d.roots[0].tree():
        if isinstance(b, NifFormat.bhkConvexVerticesShape):
            corners = [(x, y, z) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]
            b.num_vertices = 8
            b.vertices.update_size()
            for v, c in zip(b.vertices, corners):
                v.x, v.y, v.z, v.w = c[0] / HAVOK, c[1] / HAVOK, c[2] / HAVOK, 0.0
            planes = []
            for k in range(3):
                for sgn, lim in ((-1, lo[k]), (1, hi[k])):
                    n = [0.0, 0.0, 0.0]
                    n[k] = float(sgn)
                    planes.append((n, -sgn * lim / HAVOK))
            b.num_normals = 6
            b.normals.update_size()
            for v, (n, w) in zip(b.normals, planes):
                v.x, v.y, v.z, v.w = n[0], n[1], n[2], w
            return True
    return False


def _box_shape(shape, lo, hi):
    corners = [(x, y, z) for x in (lo[0], hi[0]) for y in (lo[1], hi[1]) for z in (lo[2], hi[2])]
    shape.num_vertices = 8
    shape.vertices.update_size()
    for v, c in zip(shape.vertices, corners):
        v.x, v.y, v.z, v.w = c[0] / HAVOK, c[1] / HAVOK, c[2] / HAVOK, 0.0
    planes = []
    for k in range(3):
        for sgn, lim in ((-1, lo[k]), (1, hi[k])):
            n = [0.0, 0.0, 0.0]
            n[k] = float(sgn)
            planes.append((n, -sgn * lim / HAVOK))
    shape.num_normals = 6
    shape.normals.update_size()
    for v, (n, w) in zip(shape.normals, planes):
        v.x, v.y, v.z, v.w = n[0], n[1], n[2], w


def boxes_collision(d, boxes):
    """A standing object's collision as several boxes (model space, (x0, y0, z0, x1, y1, z1) each): the template's
    fixed rigid body keeps its layer and material, its one convex shape becomes a list of convex boxes, so the
    player can walk between the object's posts and under its arms. Returns the number of boxes set."""
    for b in d.roots[0].tree():
        if isinstance(b, NifFormat.bhkRigidBody) and isinstance(b.shape, NifFormat.bhkConvexVerticesShape):
            old = b.shape
            ls = NifFormat.bhkListShape()
            ls.material = old.material
            ls.num_sub_shapes = len(boxes)
            ls.sub_shapes.update_size()
            ls.num_unknown_ints = len(boxes)
            ls.unknown_ints.update_size()
            for i, bx in enumerate(boxes):
                sh = NifFormat.bhkConvexVerticesShape()
                sh.material = old.material
                sh.radius = old.radius
                for k in range(6):
                    sh.unknown_6_floats[k] = old.unknown_6_floats[k]
                _box_shape(sh, bx[:3], bx[3:])
                ls.sub_shapes[i] = sh
            b.shape = ls
            return len(boxes)
    return 0


def geometry_first(d):
    """The root's shapes ahead of its bone nodes, as in New Vegas's own armor. With a bone node first, the game's biped
    takes the first shape alone as the piece's node ("UpperBody <form>") and leaves the others loose under the actor's
    root, where an unequip doesn't reach them: the player stepped out of the suit still drawn in it (7 Dec)."""
    root = d.roots[0]
    kids = [c for c in root.children if c is not None]
    geo = [c for c in kids if isinstance(c, NifFormat.NiTriBasedGeom)]
    rest = [c for c in kids if not isinstance(c, NifFormat.NiTriBasedGeom)]
    root.num_children = len(kids)
    root.children.update_size()
    for i, c in enumerate(geo + rest):
        root.children[i] = c


def write(d, out):
    geometry_first(d)
    with open(out, "wb") as f:
        d.write(f)


def skeleton_bones(skeleton_bytes_path):
    """{bone name: model-space Matrix44 (pyffi, row vectors)} of a New Vegas skeleton.nif."""
    d = load(skeleton_bytes_path)
    root = d.roots[0]
    out = {}
    for b in root.tree():
        if isinstance(b, NifFormat.NiNode):
            out[_name(b)] = b.get_transform(root)
    return out


def long_calves(d, skel, ext):
    """F4's suit stands on shins 1.65 times a person's (its pilot stands on pads inside them, 19 units up); New Vegas's
    wearer has a person's. The feet's bind places go `ext` units further down the calf, in the template's bones and in
    skel ({name: model-space Matrix44}); the plugin lengthens the wearer's calves by the same (pa_core.h PaLongApply)."""
    import numpy as np
    root, nodes, _shape = template_info(d)
    for s in "LR":
        calf, foot = skel["Bip01 %s Calf" % s].get_translation(), skel["Bip01 %s Foot" % s].get_translation()
        v = np.array([foot.x - calf.x, foot.y - calf.y, foot.z - calf.z])
        v *= ext / np.linalg.norm(v)
        kids = ["Bip01 %s Foot" % s, "Bip01 %s Toe0" % s]
        world = {n: np.array(nodes[n].get_transform(root).as_list()) for n in kids if n in nodes}
        for n in kids:
            if n in nodes:
                par = next((p for p in root.tree() if isinstance(p, NifFormat.NiNode) and nodes[n] in list(p.children)), root)
                if _name(par) in kids:
                    continue  # moves with the foot
                P = np.array(par.get_transform(root).as_list()) if par is not root else np.eye(4)
                loc = v @ np.linalg.inv(P[:3, :3])
                t = nodes[n].translation
                t.x, t.y, t.z = t.x + loc[0], t.y + loc[1], t.z + loc[2]
            if n in skel:
                m = skel[n]
                m.m_41, m.m_42, m.m_43 = m.m_41 + v[0], m.m_42 + v[1], m.m_43 + v[2]
        for n in world:
            got = np.array(nodes[n].get_transform(root).as_list())[3, :3] - world[n][3, :3]
            assert np.allclose(got, v, atol=0.01), (n, got, v)


def add_bones(d, skel, names):
    """Adds bones the template lacks (e.g. the right hand and the fingers), at their skeleton bind transforms, directly
    under the root as New Vegas armor NIFs keep them."""
    root, nodes, _shape = template_info(d)
    added = []
    for n in names:
        if n in nodes or n not in skel:
            continue
        b = NifFormat.NiNode()
        b.name = n.encode()
        b.flags = 14
        b.set_transform(skel[n])
        root.add_child(b)
        nodes[n] = b
        added.append(n)
    return added
