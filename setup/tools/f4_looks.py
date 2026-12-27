#!/usr/bin/env python3
"""f4_looks.py DATA NV_DATA TEXINDEX [--out DIR] [--cache DIR] [--only EDID,..] [--jobs N] [--log TSV]: what the converter,
nv_retex.py and nv_repaint.py lose of a Fallout 4 piece's look, put back (24 Dec; found by mesh_audit.py). No texture and
no colour is chosen here: Fallout 4's shapes stay on the New Vegas textures those passes gave them.

  smear      nv_repaint lays its textures out by a box projection per vertex: a triangle with corners on two of the box's
             planes got them pulled across it (37% of the large water pump). Laid out per triangle, on the plane it faces,
             the vertices between two planes split; same texture, same scale
  two        drawn from both sides where Fallout 4's shader says so and its material file is missing (meat bags, a flag)
  tile       a picture Fallout 4's material repeats (the shop counters' signs, 4 times): the repeat into the UVs
  shade      the vertex colours Fallout 4 shades a picture with (the passes only gave them to repainted shapes; nv_repaint.py asks for
             them here for what it cuts up)
  tangent    vertices whose UVs gave no tangent (New Vegas lights them black): one along the surface
  normal     a shape without a normal map: New Vegas's own flat one
  glass      Fallout 4's glass (an effect shape, which the converter leaves out): New Vegas's plain glass on it
  state      a shape Fallout 4 only shows in another state (STATE): left out
Idempotent. Reads the pieces' Fallout 4 models (F4DATA, read only). Runs after nv_swap.py. Output is game data: never in git.
"""
import argparse
import multiprocessing as mp
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import crew  # noqa: E402
import f4_piece  # noqa: E402
import mesh_audit as ma  # noqa: E402
import nv_repaint as rp  # noqa: E402
import nv_retex as rt  # noqa: E402

N = rt.NifFormat
GLASS = "textures\\clutter\\glasscleanfill01.dds"   # New Vegas's own plain glass: one even sheet, half see-through
CLEAR = 0.45   # the material's alpha over that: Fallout 4's panes are clearer
FLAT = b"textures\\shared\\flat_n.dds"
PLANES, v3, arrays, write = rp.PLANES, rp.v3, rp.arrays, rp.write
A = None


def _init(args):
    """a worker started afresh (Windows) has none of main()'s globals"""
    global A
    A = args


def zs(b):
    return b.decode("latin1") if isinstance(b, bytes) else str(b)


def relaid(a, scale, dens):
    """the arrays with the box projection made per triangle, or None: not laid out by one, or nothing is pulled"""
    V, UV, T = a["V"] * scale, a["UV"], a["T"]
    if UV is None or not len(T):
        return None
    P = np.stack([np.stack([V[:, p], -V[:, q]], 1) / dens for p, q in PLANES.values()], 1)   # (n, plane, 2)
    if (np.abs(P - UV[:, None]).max(2).min(1) < 2e-3).mean() < 0.98:
        return None
    r, ar = ma.stretch(V, UV, T)
    if ar[r > 2.5].sum() < 1.0:
        return None
    new = rp.boxed(a, scale, dens)
    return new if len(new["V"]) <= 65000 else None


def tangents(sh):
    sh.update_tangent_space(as_extra=False)
    d = sh.data
    if not d.has_normals or not len(d.tangents):
        return 0
    n = 0
    for t, b, m in zip(d.tangents, d.bitangents, d.normals):
        if not (abs(t.x) + abs(t.y) + abs(t.z) > 0.3):
            q = np.array([m.x, m.y, m.z], float)
            e = np.cross(q, np.eye(3)[np.abs(q).argmin()])
            e /= max(np.linalg.norm(e), 1e-9)
            f = np.cross(q, e)
            t.x, t.y, t.z = map(float, e)
            b.x, b.y, b.z = map(float, f)
            n += 1
    return n


def matched(M, a, solid, tree, W4):
    """the Fallout 4 shape our shape's triangles came from"""
    c = (a["V"][a["T"]].mean(1)) @ M[:3, :3].T + M[:3, 3]
    d, j = tree.query(c, distance_upper_bound=0.25)
    if not np.isfinite(d).any():  # every triangle cut anew (nv_repaint.py's clip and laid): the nearest ones
        d, j = tree.query(c)
    return solid[np.bincount(W4[j[np.isfinite(d)]]).argmax()]


def shade(a, M, src):
    """Fallout 4's vertex colours on the arrays, where they darken the shape; by place and normal: vertices share places"""
    if src.get("C") is None or not src["vcflag"] or float(src["C"][:, :3].mean()) >= 0.9:
        return False
    from scipy.spatial import cKDTree
    P = a["V"] @ M[:3, :3].T + M[:3, 3]
    Q = np.hstack([src["V"], src["N"] * 0.2])
    nn = (a["N"] if a["N"] is not None else np.zeros_like(P)) @ M[:3, :3].T
    j = cKDTree(Q).query(np.hstack([P, nn * 0.2]))[1]
    a["C"] = np.hstack([np.clip(src["C"][j][:, :3], 0, 1), np.ones((len(j), 1))])
    return True


def shaded(a, sh, root, model):
    """shade() for a shape nv_repaint.py cuts up: before that, while its triangles are still Fallout 4's"""
    from scipy.spatial import cKDTree
    solid = ma.split_f4(f4_piece.read(model))[0]
    V4, _N, _U, T4, W4 = ma.stack(solid)
    M = world(sh, root)
    shade(a, M, matched(M, a, solid, cKDTree(V4[T4].mean(1)), W4))


def world(sh, root):
    q = sh.get_transform(root)
    M = np.array(q.as_list(), float).T
    return M


_nv = None


def looks_for(tex):
    global _nv
    if _nv is None:
        idx = {}
        for line in open(A.texindex):
            m, ts = line.rstrip("\n").split("\t")
            idx[m] = set(ts.split(",")) if ts else set()
        _nv = (rt.nv_own.Data(A.nv_data), idx, {})
    if tex not in _nv[2]:
        try:
            _nv[2][tex] = rt.NVLook(tex, _nv[0], _nv[1])
        except Exception:  # noqa: BLE001
            _nv[2][tex] = None
    return _nv[2][tex]


def piece(job):
    row, path, out = job
    from scipy.spatial import cKDTree
    done = []
    f4 = f4_piece.cached(row["model"], A.cache) if A.cache else f4_piece.read(row["model"])
    solid, eff, _ = ma.split_f4(f4)
    if not solid:
        return row["edid"], done
    V4, _N, _U, T4, W4 = ma.stack(solid)
    c4 = V4[T4].mean(1)
    tree = cKDTree(c4)
    data = N.Data()
    with open(path, "rb") as h:
        data.read(h)
    root = data.roots[0]
    shapes = list(rt.geom_shapes(data))
    state = f4_piece.STATE.get(row["edid"].lower(), {})
    ours = []
    for sh in shapes:
        name = zs(sh.name)
        if name in state:
            up = next(n for n in root.tree() if isinstance(n, N.NiNode) and sh in list(n.children))
            up.remove_child(sh)
            done.append(("state", name, state[name]))
            continue
        lp = rt.lighting(sh)
        if lp is None or not lp.texture_set or name.startswith("EditorMarker"):
            continue
        d, a = sh.data, arrays(sh.data)
        if not len(a["T"]) or a["UV"] is None:
            continue
        M = world(sh, root)
        ours.append(a["V"][a["T"]].mean(1) @ M[:3, :3].T + M[:3, 3])
        src = matched(M, a, solid, tree, W4)
        b, tex = src["bgsm"] or {}, zs(lp.texture_set.textures[0]).lower().replace("/", "\\")
        kept, dirty = "\\nvws\\" in tex, False
        # drawn from both sides
        if (bool(b.get("two")) if b else src["two"]) and rt.prop(sh, N.NiStencilProperty) is None:
            st = N.NiStencilProperty()
            st.flags, st.stencil_ref, st.stencil_mask = 19840, 0, 0xFFFFFFFF   # (as fnvnif.py's double_sided)
            sh.add_property(st)
            done.append(("two", name, ""))
        if kept:
            k = np.array(b.get("uvs", (1, 1)), float)
            if np.abs(k - 1).max() > 1e-3:
                span = np.ptp(a["UV"], axis=0) / np.maximum(np.ptp(src["UV"], axis=0), 1e-6)
                if np.abs(span - 1).max() < 0.02:
                    a["UV"] = a["UV"] * k + np.array(b.get("uvo", (0, 0)), float)
                    dirty = True
                    done.append(("tile", name, "%gx%g" % tuple(k)))
            if a["C"] is None and shade(a, M, src):
                dirty = True
                done.append(("shade", name, "%.2f" % a["C"][:, :3].mean()))
        else:
            lk = looks_for(tex)
            new = relaid(a, rt.world_scale(sh, root), lk.density) if lk is not None else None
            if new is not None:
                r0, ar0 = ma.stretch(a["V"], a["UV"], a["T"])
                r1, ar1 = ma.stretch(new["V"], new["UV"], new["T"])
                done.append(("smear", name, "%.0f to %.0f of %.0f, %d to %d vertices" % (
                    ar0[r0 > 3].sum(), ar1[r1 > 3].sum(), ar0.sum(), len(a["V"]), len(new["V"]))))
                a, dirty = new, True
        if lp.texture_set.num_textures > 1 and not lp.texture_set.textures[1]:
            lp.texture_set.textures[1] = FLAT
            done.append(("normal", name, ""))
            dirty = True
        if dirty:
            write(d, a)
        q = v3(d.tangents)
        if dirty or (d.has_normals and (len(q) != d.num_vertices or (np.abs(q).sum(1) < 0.3).any())):
            n = tangents(sh)
            if n and not dirty:
                done.append(("tangent", name, "%d vertices" % n))
    # the glass
    seen = cKDTree(np.vstack(ours)) if ours else None
    for s in eff:
        if ma.effect_kind(s) != "glass" or seen is None:
            continue
        c = s["V"][s["T"]].mean(1)
        if np.isfinite(seen.query(c, distance_upper_bound=0.25)[0]).mean() > 0.5:
            continue
        lk = looks_for(GLASS)
        host = next((x for x in rt.geom_shapes(data) if rt.lighting(x) is not None), None)
        if lk is None or host is None:
            continue
        new = rp.copy_block(host)
        new.data = rp.copy_block(host.data)
        new.name = ("NVWSGlass:" + s["name"]).encode()
        for i, pr in enumerate(new.properties):
            if isinstance(pr, (N.BSShaderPPLightingProperty, N.NiMaterialProperty, N.NiAlphaProperty)):
                x = rp.copy_block(pr)
                if isinstance(pr, N.BSShaderPPLightingProperty) and pr.texture_set:
                    x.texture_set = rp.copy_block(pr.texture_set)
                new.properties[i] = x
        for pr in [p for p in new.properties if isinstance(p, N.NiStencilProperty)]:
            new.remove_property(pr)
        r, t = new.rotation, new.translation
        r.set_identity()
        t.x = t.y = t.z = 0.0
        new.scale = 1.0
        ax = np.abs(s["N"]).argmax(1)
        uv = np.array([(s["V"][i][PLANES[k][0]], -s["V"][i][PLANES[k][1]]) for i, k in enumerate(ax)]) / lk.density
        new.data.has_vertex_colors = False
        new.data.vertex_colors.update_size()
        g = dict(V=s["V"], N=s["N"], C=None, UV=uv, T=s["T"])
        write(new.data, relaid(g, 1.0, lk.density) or g)
        rp.set_look(new, rt.lighting(new), lk)
        ap, mat = rt.prop(new, N.NiAlphaProperty), rt.prop(new, N.NiMaterialProperty)
        if ap is None:
            ap = N.NiAlphaProperty()
            new.add_property(ap)
        ap.flags, ap.threshold = 4333, 0   # blended
        if mat is not None:
            mat.alpha = CLEAR
        if (s["bgsm"] or {}).get("two"):
            st = N.NiStencilProperty()
            st.flags, st.stencil_ref, st.stencil_mask = 19840, 0, 0xFFFFFFFF
            new.add_property(st)
        root.add_child(new)
        new.data.update_center_radius()
        tangents(new)
        done.append(("glass", s["name"], "%d triangles" % len(s["T"])))
    if done:
        dst = Path(out) if out else path
        dst.parent.mkdir(parents=True, exist_ok=True)
        with open(dst, "wb") as h:
            data.write(h)
    return row["edid"], done


def one(job):
    try:
        return piece(job)
    except Exception:  # noqa: BLE001
        import traceback
        return job[0]["edid"], [("FAILED", "", traceback.format_exc().replace("\n", " | "))]


def main():
    global A
    ap = argparse.ArgumentParser()
    ap.add_argument("data")
    ap.add_argument("nv_data")
    ap.add_argument("texindex")
    ap.add_argument("--out", help="a folder for the changed meshes (else in place)")
    ap.add_argument("--cache")
    ap.add_argument("--only")
    ap.add_argument("--jobs", type=int, default=min(24, mp.cpu_count()))
    ap.add_argument("--log")
    A = ap.parse_args()
    D = Path(A.data)
    L = (D / "NVWorkshop/pieces.tsv").read_text(errors="replace").splitlines()
    rows = [dict(zip(L[0].split("\t"), l.split("\t"))) for l in L[1:]]
    only = set(A.only.lower().split(",")) if A.only else None
    jobs = []
    for r in rows:
        p = D / "meshes/nvws" / (r["edid"].lower() + ".nif")
        if r.get("nvmesh") or not p.exists() or (only and r["edid"].lower() not in only) or r["model"].lower().startswith("markers\\"):
            continue
        jobs.append((r, p, str(Path(A.out) / "meshes/nvws" / p.name) if A.out else ""))
    with crew.pool(A.jobs, _init, (A,), crew.FORK) as pool:
        res = sorted(pool.imap_unordered(one, jobs, chunksize=2), key=lambda x: x[0])
    n = {}
    for e, ds in res:
        for k in {d[0] for d in ds}:
            n.setdefault(k, [0, 0])[0] += 1
        for d in ds:
            n[d[0]][1] += 1
            if d[0] == "FAILED":
                print("  %s: %s" % (e, d[2]))
    print("f4_looks: %d pieces of %d changed; %s" % (sum(bool(d) for _e, d in res), len(jobs),
          ", ".join("%s %d shapes in %d pieces" % (k, v[1], v[0]) for k, v in sorted(n.items()))))
    if A.log:
        Path(A.log).write_text("piece\twhat\tshape\tnote\n" + "".join("%s\t%s\n" % (e, "\t".join(d)) for e, ds in res for d in ds))
    sys.exit(1 if "FAILED" in n else 0)


if __name__ == "__main__":
    main()
