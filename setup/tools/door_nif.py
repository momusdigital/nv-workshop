"""door_nif.py: Fallout 4's workshop doors and gates as New Vegas doors that open (13 Dec, playtest: "I put up a gate,
but it doesn't actually open. It's like a wall").

How F4 does it (the NIFs, read with nifgen): each DOOR piece's model has a NiControllerManager with two sequences, Open
and Close, each a NiTransformInterpolator of XYZ rotation keys on the door's moving node (b_HINGE on the doors, b_GATE
on the picket and deer fence gates, GateR and GateL on the junk wall gate). The leaf's shapes are skinned to that node
(a door's frame to b_ROOT), or sit under it unskinned (the junk wall gate). F4's DOOR record plays them on activation
(TESObjectDOOR); the keys' text keys name its sounds ("Sound: DRSWoodSingleShack01Open").

How New Vegas does it (the game's own picket gate, clutter\\fence\\NV_FencePickCleanGate.NIF, the template here): the
same NiControllerManager with Open and Close sequences (cycle CLAMP) on the moving node through a
NiMultiTargetTransformController, a NiDefaultAVObjectPalette naming the nodes, BSXFlags 11, and the moving node carries
its own bhkCollisionObject (flags 41) with a keyframed rigid body (layer 2 ANIMSTATIC, motion 6, quality 2), so the
leaf's collision swings with it. The DOOR record (NVFencePickCleanGate 0010664D, cloned) plays them on activation and
its SNAM/ANAM are the open and close sounds.

So the converter keeps F4's moving node at its rest place, its keys as they are, the leaf's triangles in that node's
space with their own boxes as collision, the frame's triangles and boxes on the root as before, and writes a DOOR.
"""
import io
import sys
from pathlib import Path

import numpy as np

GATE_TEMPLATE = r"meshes\clutter\fence\NV_FencePickCleanGate.NIF"
FIXED = 7  # hkpMotion's MOTION_FIXED, as New Vegas's NIFs number it
DOOR_SRC = 0x0010664D  # NVFencePickCleanGate: the DOOR cloned for each door piece (model, bounds, name, sounds replaced)

# open / close sounds (New Vegas SOUN form IDs), by the words of F4's own sound text key, else of the piece's name
SOUNDS = [
    (("gatewood", "picket"), (0x00095D30, 0x00095D31)),          # DRSFencePicket
    (("deer", "wire", "chain"), (0x00024446, 0x00024447)),       # DRSGateChainLink02
    (("junkwallgate", "gate"), (0x00088B1A, 0x00088B1B)),        # DRSGateOasis01
    (("mesh", "util", "steam", "ind", "metal"), (0x00089F70, 0x00089F71)),  # DRSMetalIndustrialSingle
    (("broke",), (0x0001ECDC, 0x0001ECDD)),                      # DRSWoodOfficeSingleBroken01
    (("",), (0x0007865A, 0x0007865B)),                           # DRSWoodSingleLightOld01
]


def sounds_for(f4edid, f4sound):
    words = (f4sound or "").lower() + " " + f4edid.lower()
    for keys, ids in SOUNDS:
        if any(k in words for k in keys):
            return ids
    return SOUNDS[-1][1]


def _keygroup(g):
    if g is None or not g.num_keys:
        return None
    def val(v):  # a rotation key's float, or a translation key's Vector3
        if v is None:
            return 0.0
        try:
            return float(v)
        except TypeError:
            return tuple(float(c) for c in v)
    ks = []
    for k in g.keys:
        ks.append((float(k.time), val(k.value), val(getattr(k, "forward", None)), val(getattr(k, "backward", None))))
    return _interp(g.interpolation), ks


def _interp(it):
    """nifgen's KeyType as New Vegas's number (1 linear, 2 quadratic, 3 TBC, 4 XYZ, 5 const)"""
    names = {"LINEAR_KEY": 1, "QUADRATIC_KEY": 2, "TBC_KEY": 3, "XYZ_ROTATION_KEY": 4, "CONST_KEY": 5}
    return names.get(str(it).split(".")[-1], int(it) if str(it).isdigit() else 1)


def f4_anim(nif_path):
    """F4 door NIF's Open and Close: {"seqs": {name: dict(start, stop, blocks=[dict(node, xyz=[group]*3 or None,
    trans=group or None)]), "sound": first sound text key}, "nodes": set of moving node names}, or None."""
    from nifgen.formats.nif import NifFile
    d = NifFile.from_path(str(nif_path))
    seqs, nodes, sound = {}, set(), ""
    for b in d.blocks:
        if type(b).__name__ != "NiControllerSequence" or str(b.name) not in ("Open", "Close"):
            continue
        blocks = []
        for cb in b.controlled_blocks:
            it = cb.interpolator
            if it is None or type(it).__name__ != "NiTransformInterpolator" or it.data is None:
                continue
            dd = it.data
            xyz = None
            if str(dd.rotation_type).endswith("XYZ_ROTATION_KEY"):
                xyz = [_keygroup(g) for g in dd.xyz_rotations]
            elif dd.num_rotation_keys:
                raise ValueError("quaternion keys on %s: not handled" % cb.node_name)
            blocks.append(dict(node=str(cb.node_name), xyz=xyz, trans=_keygroup(dd.translations)))
            nodes.add(str(cb.node_name))
        if b.text_keys is not None:
            for k in b.text_keys.text_keys:
                v = str(k.value)
                if v.startswith("Sound:") and str(b.name) == "Open" and not sound:
                    sound = v.split(":", 1)[1].strip()
        seqs[str(b.name)] = dict(start=float(b.start_time), stop=float(b.stop_time), blocks=blocks)
    if set(seqs) != {"Open", "Close"} or not nodes:
        return None
    # each moving node's own (local) transform and its nearest moving ancestor: a knob that turns on a door that
    # swings is keyed relative to the door (Workshop_BldWoodPDoor01: DoorKnob06 under the door's node)
    parents = {}
    for b in d.blocks:
        for c in (getattr(b, "children", None) or []):
            if c is not None:
                parents[id(c)] = b
    local, above = {}, {}
    for b in d.blocks:
        if type(b).__name__ in ("NiNode", "BSFadeNode") and str(b.name) in nodes:
            r = b.rotation
            R = np.array([[r.m_11, r.m_12, r.m_13], [r.m_21, r.m_22, r.m_23], [r.m_31, r.m_32, r.m_33]], float).T
            local[str(b.name)] = (R, np.array(list(b.translation), float), float(b.scale))
            p = parents.get(id(b))
            while p is not None and str(p.name) not in nodes:
                p = parents.get(id(p))
            above[str(b.name)] = str(p.name) if p is not None else None
    if set(local) != nodes:
        return None
    return dict(seqs=seqs, nodes=nodes, sound=sound, local=local, above=above)


def tri_nodes(sh, moving):
    """The moving node each of shape sh's triangles follows (None: the frame). Skinned: the bone with the most weight
    over the triangle's corners; unskinned: the nearest moving node among its ancestors."""
    m = len(sh.tris)
    out = np.array([None] * m, dtype=object)
    if sh.weights:
        names = list(sh.weights)
        W = np.stack([np.asarray(sh.weights[n], float) for n in names], 1)  # (verts, bones)
        tw = W[np.asarray(sh.tris)].sum(1)  # (tris, bones)
        best = np.argmax(tw, 1)
        for i, n in enumerate(names):
            if n in moving:
                out[best == i] = n
        return out
    for n in getattr(sh, "path", []):
        if n in moving:
            out[:] = n
            break
    return out


def used(V, T):
    """V cut to the vertices triangles T use, and T renumbered to match"""
    T = np.asarray(T)
    keep = np.unique(T.ravel())
    remap = np.full(len(V), -1, int)
    remap[keep] = np.arange(len(keep))
    return np.asarray(V)[keep], remap[T]


def _quat(R):
    """(w, x, y, z) of rotation matrix R (column vectors). The interpolator's default pose only: every F4 door's
    moving node rests unrotated (identity), and its XYZ keys set the rotation while it plays."""
    w = np.sqrt(max(0.0, 1.0 + R[0, 0] + R[1, 1] + R[2, 2])) / 2.0
    if w < 1e-6:
        return 1.0, 0.0, 0.0, 0.0
    return (float(w), float((R[2, 1] - R[1, 2]) / (4 * w)), float((R[0, 2] - R[2, 0]) / (4 * w)),
            float((R[1, 0] - R[0, 1]) / (4 * w)))


def _set_keys(pyffi_group, grp):
    if grp is None:
        pyffi_group.num_keys = 0
        pyffi_group.keys.update_size()
        return
    interp, ks = grp
    # pyffi fixes a key's layout when the group is made (the template's rotation groups are quadratic: 4 floats a
    # key), and writing a linear group into one put 4 floats where the reader takes 2 ("array too long", 13 Dec). So a
    # quadratic group takes linear keys as quadratic ones with the segments' slopes for tangents (the same line; F4's
    # linear rotation groups here are all constant: one key, or two of the same value).
    fixed = int(pyffi_group.interpolation) if pyffi_group.num_keys else None
    if fixed == 2 and interp == 1 and not isinstance(ks[0][1], tuple):
        v = [k[1] for k in ks]
        ks = [(t, val, (v[i + 1] - val) if i + 1 < len(v) else 0.0, (val - v[i - 1]) if i else 0.0)
              for i, (t, val, _, _) in enumerate(ks)]
        interp = 2
    elif fixed is not None and fixed != interp:
        raise ValueError("key group fixed at interpolation %d, keys are %d" % (fixed, interp))
    pyffi_group.interpolation = interp
    pyffi_group.num_keys = len(ks)
    pyffi_group.keys.update_size()
    for k, (t, v, f, bk) in zip(pyffi_group.keys, ks):
        k.time = t
        if isinstance(v, tuple):  # a translation key: Vector3 value and tangents
            for dst, src in ((k.value, v), (k.forward, f), (k.backward, bk)):
                if isinstance(src, tuple):
                    dst.x, dst.y, dst.z = src
        else:
            k.value, k.forward, k.backward = v, f, bk


def _list_shape(old_shape, boxes):
    """A bhkListShape of convex boxes (node space, game units) with the template shape's material and radius."""
    from pyffi.formats.nif import NifFormat
    import fnvnif
    ls = NifFormat.bhkListShape()
    ls.material = old_shape.material
    ls.num_sub_shapes = len(boxes)
    ls.sub_shapes.update_size()
    ls.num_unknown_ints = len(boxes)
    ls.unknown_ints.update_size()
    for i, bx in enumerate(boxes):
        sh = NifFormat.bhkConvexVerticesShape()
        sh.material = old_shape.material
        sh.radius = old_shape.radius
        for k in range(6):
            sh.unknown_6_floats[k] = old_shape.unknown_6_floats[k]
        fnvnif._box_shape(sh, bx[:3], bx[3:])
        ls.sub_shapes[i] = sh
    return ls


def gate_template(nv):
    """A fresh copy of New Vegas's picket gate NIF (pyffi), one per moving node: its keyframed collision object."""
    from pyffi.formats.nif import NifFormat
    d = NifFormat.Data()
    d.read(io.BytesIO(nv.read(GATE_TEMPLATE)))
    return d


def build(tpl, nv, anim, rest, leaf_shapes, leaf_boxes):
    """Makes tpl (the piece's NIF, its frame already on the root with its collision) a New Vegas door.
    rest: {moving node: (R 3x3, t 3)} its rest place in model space; leaf_shapes: {node: [pyffi shapes made by
    fnvnif.add_part from node-space vertices, still under the root]}; leaf_boxes: {node: [(x0, y0, z0, x1, y1, z1)] in
    node space}. Returns the number of moving nodes."""
    from pyffi.formats.nif import NifFormat
    root = tpl.roots[0]
    hinges = {}

    def place(node, R, t):
        node.translation.x, node.translation.y, node.translation.z = (float(v) for v in t)
        M = node.rotation
        M.m_11, M.m_12, M.m_13 = (float(v) for v in R.T[0])  # NIF rotations are stored transposed (f4nif._rot)
        M.m_21, M.m_22, M.m_23 = (float(v) for v in R.T[1])
        M.m_31, M.m_32, M.m_33 = (float(v) for v in R.T[2])
        node.scale = 1.0

    # parents before children, so a knob goes under its door's node
    order, left = [], set(anim["nodes"])
    while left:
        ready = sorted(n for n in left if anim["above"][n] is None or anim["above"][n] in order)
        if not ready:
            raise ValueError("moving nodes in a loop: %s" % sorted(left))
        order += ready
        left -= set(ready)
    for name in order:
        Rw, tw = rest[name]  # its world place at rest (model space)
        Rl, tl, sl = anim["local"][name]  # F4's local transform (relative to its F4 parent), what the keys animate
        if abs(sl - 1.0) > 1e-3:
            raise ValueError("%s is scaled (%.3f): not handled" % (name, sl))
        # its F4 parent's world place, and where we hang it: under the nearest moving ancestor (its world place Ra,
        # ta) or the root, through a fixed anchor node for whatever stands between (none when that is identity)
        Rp, tp = Rw @ Rl.T, tw - (Rw @ Rl.T) @ tl
        up = anim["above"][name]
        Ra, ta = rest[up] if up else (np.eye(3), np.zeros(3))
        Rx, tx = Ra.T @ Rp, Ra.T @ (tp - ta)
        parent = hinges[up] if up else root
        if not (np.allclose(Rx, np.eye(3), atol=1e-4) and np.allclose(tx, 0.0, atol=1e-3)):
            anchor = NifFormat.NiNode()
            anchor.name = (name + "_Anchor").encode()
            anchor.flags = 14
            place(anchor, Rx, tx)
            parent.add_child(anchor)
            parent = anchor
        node = NifFormat.NiNode()
        node.name = name.encode()
        node.flags = 14
        place(node, Rl, tl)
        for sh in leaf_shapes.get(name, []):
            root.remove_child(sh)
            node.add_child(sh)
        boxes = leaf_boxes.get(name) or []
        if boxes:
            g = gate_template(nv)
            co = next(b for b in g.roots[0].tree() if isinstance(b, NifFormat.bhkCollisionObject))
            co.body.shape = _list_shape(co.body.shape, boxes)
            co.target = node
            node.collision_object = co
        parent.add_child(node)
        hinges[name] = node

    # BSXFlags: animated, havok, complex (the template gate's 11)
    for e in root.extra_data_list:
        if isinstance(e, NifFormat.BSXFlags):
            e.integer_data = int(e.integer_data) | 11
            break
    else:
        bx = NifFormat.BSXFlags()
        bx.name = b"BSX"
        bx.integer_data = 11
        root.add_extra_data(bx)

    # The controller blocks are New Vegas's own gate's, re-pointed and given F4's keys: a NiTransformData made fresh
    # with pyffi wrote a file the reader (and so the game) can't read back ("array too long"), the template's own
    # rewrites cleanly. One more template copy per extra moving node gives its interpolators.
    g0 = gate_template(nv)
    cm = g0.roots[0].controller
    mt = cm.next_controller
    pal = cm.object_palette
    cm.target = root
    mt.target = root
    mt.num_extra_targets = len(hinges)
    mt.extra_targets.update_size()
    for i, n in enumerate(hinges.values()):
        mt.extra_targets[i] = n
    named = [root] + list(hinges.values())
    pal.num_objs = len(named)
    pal.objs.update_size()
    for o, n in zip(pal.objs, named):
        o.name, o.av_object = n.name, n
    seqs = {bytes(sq.name).decode(): sq for sq in cm.controller_sequences}
    spare = []  # (sequence name, interpolator) from further template copies

    def interp_for(sname, k):
        if k == 0:
            return seqs[sname].controlled_blocks[0].interpolator
        while not any(sn == sname for sn, _ in spare):
            for sq in gate_template(nv).roots[0].controller.controller_sequences:
                spare.append((bytes(sq.name).decode(), sq.controlled_blocks[0].interpolator))
        idx = next(i for i, (sn, _) in enumerate(spare) if sn == sname)
        return spare.pop(idx)[1]

    for sname in ("Open", "Close"):
        s = anim["seqs"][sname]
        seq = seqs[sname]
        seq.start_time, seq.stop_time = s["start"], s["stop"]
        seq.target_name = root.name
        tk = seq.text_keys
        tk.num_text_keys = 2
        tk.text_keys.update_size()
        tk.text_keys[0].time, tk.text_keys[0].value = 0.0, b"start"
        tk.text_keys[1].time, tk.text_keys[1].value = s["stop"], b"end"
        blocks = [b for b in s["blocks"] if b["node"] in hinges]
        its = [interp_for(sname, k) for k in range(len(blocks))]
        first = seq.controlled_blocks[0]
        seq.num_controlled_blocks = len(blocks)
        seq.controlled_blocks.update_size()
        for cb, b, it in zip(seq.controlled_blocks, blocks, its):
            node = hinges[b["node"]]
            it.translation.x, it.translation.y, it.translation.z = (node.translation.x, node.translation.y,
                                                                    node.translation.z)
            it.rotation.w, it.rotation.x, it.rotation.y, it.rotation.z = _quat(anim["local"][b["node"]][0])
            it.scale = 1.0
            td = it.data
            if b["xyz"] is not None:
                for k in range(3):
                    _set_keys(td.xyz_rotations[k], b["xyz"][k])
            else:
                for k in range(3):
                    _set_keys(td.xyz_rotations[k], (1, [(0.0, 0.0, 0.0, 0.0)]))
            _set_keys(td.translations, b["trans"])
            _set_keys(td.scales, None)
            cb.interpolator = it
            cb.controller = mt
            cb.priority = first.priority
            cb.node_name = node.name
            cb.controller_type = b"NiTransformController"
    root.controller = cm
    # The frame's fixed bodies come from the piece's template, New Vegas's workbench, whose mass is 500: a gate opened, stored and
    # placed again fell over (25 Dec, pieces_test: 00091B, 000902, 000886, every time; 6 of 6 stand with none)
    for b in root.tree():
        if isinstance(b, NifFormat.bhkRigidBody) and b.motion_system == FIXED:
            b.mass = 0.0
    return len(hinges)


def check(path):
    """Reads a written door NIF back (pyffi, as the game must): its Open and Close sequences and their keyed nodes.
    Raises if it doesn't read (a NIF the reader can't read, the game can't either), or if its frame could fall."""
    from pyffi.formats.nif import NifFormat
    d = NifFormat.Data()
    with open(path, "rb") as f:
        d.read(f)
    cm = d.roots[0].controller
    out = []
    for sq in cm.controller_sequences:
        out.append("%s %.2fs %s" % (bytes(sq.name).decode(), sq.stop_time,
                                    "+".join(bytes(cb.node_name).decode() for cb in sq.controlled_blocks)))
    names = {o.split()[0] for o in out}
    if names != {"Open", "Close"}:
        raise ValueError("door NIF has sequences %s" % sorted(names))
    heavy = [b.mass for b in d.roots[0].tree() if isinstance(b, NifFormat.bhkRigidBody) and b.motion_system == FIXED and b.mass > 0]
    if heavy:
        raise ValueError("%d fixed bodies with a mass (%.0f): it falls once opened, stored and placed" % (len(heavy), heavy[0]))
    return ", ".join(out)


def door_record(esm, esp, mod_index, rec, sounds, name):
    """The DOOR record for a door piece: NVFencePickCleanGate's, with our model, bounds, name and sounds."""
    import struct
    h, d = esp.find_record(esm, "DOOR", DOOR_SRC)
    subs = {"OBND": struct.pack("<6h", *rec["obnd"]), "MODL": esp.zstr(rec["rel"]), "FULL": esp.zstr(name),
            "SNAM": struct.pack("<I", sounds[0]), "ANAM": struct.pack("<I", sounds[1])}
    return "DOOR", esp.clone("DOOR", h, d, (mod_index << 24) | rec["fid"], rec["edid"], set_subs=subs)


def main():
    """door_nif.py DATA: check() on every door of a built Data folder (tier0.sh)"""
    lines = (Path(sys.argv[1]) / "NVWorkshop/pieces.tsv").read_text(errors="replace").splitlines()
    rows = [dict(zip(lines[0].split("\t"), l.split("\t"))) for l in lines[1:]]
    n = bad = 0
    for r in rows:
        if r["type"] != "DOOR" or r["status"] != "ok":
            continue
        n += 1
        name = r["edid"].lower()
        try:
            check(Path(sys.argv[1]) / "meshes/nvws" / (name + ".nif"))
        except Exception as x:
            bad += 1
            print("FAIL %s: %s" % (r["edid"], x))
    print("door_nif: %d doors read back, %d wrong" % (n, bad))
    return 1 if bad or not n else 0


if __name__ == "__main__":
    sys.exit(main())
