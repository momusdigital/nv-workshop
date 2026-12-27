"""f4_havok.py: Fallout 4's own collision out of a nif's bhkPhysicsSystem (a Havok 2014 64-bit packfile), for the mesh
audit: what a player really bumps into and stands on in Fallout 4. Reads the shapes the workshop pieces use: convex
polytopes, spheres, capsules, the compressed triangle mesh and the compound of these. Units: Havok's x HK."""
import struct

import numpy as np

HK = 1.0 / 0.0142875  # game units in a Havok unit


class Pack:
    def __init__(self, b):
        self.b = b
        n = struct.unpack_from("<i", b, 20)[0]
        secs = {}
        o = 0x40
        # section headers: 19 characters and 0xff, then the data's start and the fixups' (relative) ones
        while len(secs) < n:
            name = b[o:o + 19].split(b"\0")[0].decode()
            secs[len(secs)] = (name,) + struct.unpack_from("<7I", b, o + 20)
            o += 0x40 if b[o + 0x30:o + 0x40] == b"\xff" * 16 or True else 0x30
        self.names = next(s for s in secs.values() if s[0] == "__classnames__")
        self.data = next(s for s in secs.values() if s[0] == "__data__")
        s, d = self.data, self.data[1]
        self.ptr, self.cls = {}, {}
        for p in range(d + s[2], d + s[3] - 7, 8):
            a, t = struct.unpack_from("<II", b, p)
            if a != 0xFFFFFFFF:
                self.ptr[a] = t
        for p in range(d + s[3], d + s[4] - 11, 12):
            a, _sec, t = struct.unpack_from("<III", b, p)
            if a != 0xFFFFFFFF:
                self.ptr[a] = t
        for p in range(d + s[4], d + s[5] - 11, 12):
            a, _sec, t = struct.unpack_from("<III", b, p)
            if a != 0xFFFFFFFF:
                q = self.names[1] + t
                self.cls[a] = b[q:b.index(b"\0", q)].decode()
        self.d = d

    def u(self, fmt, o):
        return struct.unpack_from("<" + fmt, self.b, self.d + o)

    def arr(self, o):  # hkArray: (where, count)
        return self.ptr.get(o), self.u("i", o + 8)[0]


def _quat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _mesh(p, o):
    """the triangles (n, 3, 3) of a hknpCompressedMeshShape at o"""
    data = p.ptr[next(k for k in sorted(p.ptr) if k > o and p.cls.get(p.ptr[k]) == "hknpCompressedMeshShapeData")]
    t = data + 0x10
    dlo, dhi = np.array(p.u("4f", t + 0x10)[:3]), np.array(p.u("4f", t + 0x20)[:3])
    base = t + 0x30
    # numPrimitiveKeys, bitsPerKey, maxKeyValue, (4 to align), then five arrays
    arrs = [p.arr(base + 0x10 + 16 * k) for k in range(5)]
    (so, sn), (po, pn), (io, inn), (vo, vn), (wo, wn) = arrs
    prim = np.frombuffer(p.b, np.uint8, pn * 4, p.d + po).reshape(-1, 4) if pn else np.zeros((0, 4), np.uint8)
    sidx = np.frombuffer(p.b, np.uint16, inn, p.d + io) if inn else np.zeros(0, np.uint16)
    pv = np.frombuffer(p.b, np.uint32, vn, p.d + vo) if vn else np.zeros(0, np.uint32)
    sv = np.frombuffer(p.b, np.uint64, wn, p.d + wo) if wn else np.zeros(0, np.uint64)
    shared = np.stack([(sv & np.uint64(0x1FFFFF)).astype(float) / 0x1FFFFF,
                       ((sv >> np.uint64(21)) & np.uint64(0x1FFFFF)).astype(float) / 0x1FFFFF,
                       (sv >> np.uint64(42)).astype(float) / 0x3FFFFF], 1) * (dhi - dlo) + dlo if wn else np.zeros((0, 3))
    out = []
    for i in range(sn):
        s = so + i * 0x60
        cp = np.array(p.u("6f", s + 0x30))
        firstv, sh, pr, _runs = p.u("4I", s + 0x48)
        npv, _npi = p.u("2B", s + 0x58)
        P = pv[firstv:firstv + npv]
        L = np.stack([P & 0x7FF, (P >> 11) & 0x7FF, P >> 22], 1).astype(float) * cp[3:] + cp[:3]
        first, count = pr >> 8, pr & 0xFF
        sfirst = sh >> 8
        for a in prim[first:first + count]:
            if tuple(a) == (0xDE, 0xAD, 0xDE, 0xAD):
                continue
            ix = [int(k) for k in a]
            if any(k >= npv and (sfirst + k - npv >= len(sidx) or sidx[sfirst + k - npv] >= len(shared)) for k in ix):
                continue  # (two pieces have a primitive naming a vertex that isn't there)
            q = [L[k] if k < npv else shared[int(sidx[sfirst + k - npv])] for k in ix]
            out.append((q[0], q[1], q[2]))
            if a[2] != a[3]:
                out.append((q[0], q[2], q[3]))
    return np.array(out).reshape(-1, 3, 3)


def _shape(p, o, R, t, s, out):
    c = p.cls.get(o, "?")
    rad = p.u("f", o + 0x14)[0]
    if c == "hknpDynamicCompoundShape" or c == "hknpStaticCompoundShape":
        # its instances: hkFreeListArray<hknpShapeInstance>, 0x80 each (transform, scale, shape)
        k = next(k for k in sorted(p.ptr) if o + 0x28 < k < o + 0xC0 and p.ptr[k] not in p.cls)
        w, n = p.arr(k)
        for i in range(n):
            q = w + i * 0x80
            if q + 0x50 not in p.ptr:
                continue
            m = np.array(p.u("16f", q)).reshape(4, 4)
            Ri, ti = m[:3, :3].T, m[3, :3]
            si = np.array(p.u("3f", q + 0x40))
            _shape(p, p.ptr[q + 0x50], R @ Ri, R @ (ti * s) + t, s * si, out)
        return
    if c == "hknpCompressedMeshShape":
        T = _mesh(p, o)
        out.append(dict(kind="mesh", T=((T * s) @ R.T + t) * HK, r=max(rad, 0.0) * HK))
        return
    if c in ("hknpConvexPolytopeShape", "hknpSphereShape", "hknpCapsuleShape", "hknpConvexShape", "hknpBoxShape"):
        n, off = p.u("2H", o + 0x30)
        V = np.array([p.u("3f", o + 0x30 + off + 16 * i) for i in range(n)])
        out.append(dict(kind=c[4:-5].lower(), V=((V * s) @ R.T + t) * HK, r=max(rad, 0.0) * HK))
        return
    out.append(dict(kind="unread:" + c))


def bodies(blob):
    """[dict(layer, shapes)] of a bhkPhysicsSystem's bytes, by body id; the shapes in their node's space"""
    p = Pack(blob)
    root = next(o for o, c in p.cls.items() if c == "hknpPhysicsSystemData")
    w, n = p.arr(root + 0x40)
    out = []
    for i in range(n):
        q = w + i * 0x60
        flt = p.u("I", q + 0x14)[0]
        b = dict(layer=flt & 0x7F, motion=p.u("I", q + 0x0C)[0], pos=np.array(p.u("3f", q + 0x30)) * HK,
                 rot=_quat(p.u("4f", q + 0x40)), shapes=[])
        if q in p.ptr:
            _shape(p, p.ptr[q], np.eye(3), np.zeros(3), np.ones(3), b["shapes"])
        out.append(b)
    return out


def piece_collision(d):
    """an f4_piece.read dict's collision in model space: [dict(node, layer, kind, T or V, r)]"""
    out, done = [], {}
    for c in d["col"]:
        if c["sys"] not in d["hk"]:
            continue
        if c["sys"] not in done:
            done[c["sys"]] = bodies(d["hk"][c["sys"]])
        bs = done[c["sys"]]
        if c["body"] >= len(bs):
            continue
        b = bs[c["body"]]
        M = c["M"]
        for s in b["shapes"]:
            s = dict(s, node=c["node"], layer=b["layer"], motion=b["motion"], pos=b["pos"])
            for k in ("T", "V"):
                if k in s:
                    s[k] = s[k] @ M[:3, :3].T + M[:3, 3]
            out.append(s)
    return out
