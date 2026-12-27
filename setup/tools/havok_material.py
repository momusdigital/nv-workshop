#!/usr/bin/env python3
"""havok_material.py DATA [--dry] [--log OUT.tsv] [--jobs N]: each converted piece's collision says what it is made of (23 Dec; the
creator: settlement barricades should break with NV Destruction, "the wooden ones or the sheet metal ones").

The converter gives every piece its template's collision material, 11 (HEAVY METAL): bullets spark on planks, steps ring,
and NV Destruction leaves heavy metal alone. This runs after nv_repaint.py and nv_swap.py, which settle each surface's New
Vegas texture, and gives every collision box of a piece the material of the surface it covers (by triangle area within
REACH of its faces), as New Vegas's own objects with those textures have it:

  wood 9            planks, plywood, painted wood (its fences, shacks, shelves)
  sheet metal 17    corrugated sheets, thin metal shelves (its shacks' sheets, scaffolds, signs)
  hollow metal 16   panelled metal (26 of its 29 models on metalpanelbase01)
  metal 5           solid metal: cabinets, frames, plates, pipes, and chain-link (24 of its 25 models on the fence kit)
  stone 0           concrete and brick (its walls and barriers)
  cloth 1           tarps, tents, flags

A box over nothing named here takes the piece's main material; a piece with none keeps 11. NAMES: pieces whose Fallout 4
object is one thing and whose New Vegas paint is another. The machines (power.txt: generators, lamps, pylons, turrets) keep
11, whatever their paint, so nothing wears them down. Every run works from the meshes alone and writes only what differs, so
a rerun changes nothing; a door's own numbers (door_nif.py) and New Vegas's meshes (meshes\\nvws\\nv) stay.
"""
import os
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat

import crew

STONE, CLOTH, METAL, WOOD, HEAVY_METAL, CHAIN, HOLLOW, SHEET = 0, 1, 5, 9, 11, 13, 16, 17
WORD = {STONE: "stone", CLOTH: "cloth", METAL: "metal", WOOD: "wood", HEAVY_METAL: "kept", CHAIN: "chain", HOLLOW: "hollow metal", SHEET: "sheet metal"}
KIND = [(METAL, r"chainlink|cagemesh|fencegrid|metalpiperust|barbedwire|pbfence|wiremesh|shoppingcart|lampchain"),
        (HOLLOW, r"metalpanelbase"),
        (WOOD, r"offwood|boards\.dds|farmwood|shelveswooden|craftsmansiding|plank|picket|wood"),
        (SHEET, r"corrugatedmetal|metalscrapshingles06|shelvesmetal"),
        (STONE, r"concrete|craftsmanbricks|cinder|thetops-plaster"),
        (CLOTH, r"ghtarp|refugee-tent|cloth|flag|canvas|(?<!d)rug|mattress"),
        (METAL, r"metal|(?<!de)sign(?!al)|edgetrim")]
# F4's white picket fence shares a trim texture, which the repaint takes for metal; its steel wall shelves with a wood name
# are painted as metal and stay so
NAMES = [(WOOD, r"^nvwspicketfence")]
OUR_MATERIALS = {STONE, CLOTH, METAL, WOOD, HEAVY_METAL, CHAIN, HOLLOW, SHEET}
REACH = 5.0   # game units: a voxel box stands this far off its surface at most (its radius included)
UNIT = 6.9991  # game units per Havok unit
STEP = 6.0    # one sample point per STEP x STEP of a triangle


def kind(tex):
    return next((m for m, rx in KIND if re.search(rx, tex)), None)


def samples(V, T):
    """points over the triangles and the area each stands for"""
    a, b, c = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]
    ar = np.linalg.norm(np.cross(b - a, c - a), axis=1) / 2
    n = np.clip(np.ceil(np.sqrt(ar) / STEP).astype(int), 1, 24)
    P, W = [], []
    for k in np.unique(n):
        s = n == k
        g = [((i + (1 / 3 if j2 == 0 else 2 / 3)) / k, (j + (1 / 3 if j2 == 0 else 2 / 3)) / k)
             for i in range(k) for j in range(k) for j2 in (0, 1) if i + j + 1 + j2 <= k]
        for u, v in g:
            P.append(a[s] + u * (b[s] - a[s]) + v * (c[s] - a[s]))
            W.append(ar[s] / len(g))
    return np.concatenate(P), np.concatenate(W)


def surfaces(d):
    """points, areas and material (-1: none of ours) of everything the piece shows, in the root's space"""
    P, W, K = [], [], []
    root = d.roots[0]
    for b in root.tree():
        if not isinstance(b, NifFormat.NiTriBasedGeom) or not b.data or not b.data.num_vertices:
            continue
        tex = next((p.texture_set.textures[0].decode("latin1").lower() for p in b.properties
                    if getattr(p, "texture_set", None)), "")
        T = np.array(b.data.get_triangles())
        if not len(T):
            continue
        m = b.get_transform(root)
        M = np.array([[m.m_11, m.m_12, m.m_13], [m.m_21, m.m_22, m.m_23], [m.m_31, m.m_32, m.m_33]])
        V = np.array([[v.x, v.y, v.z] for v in b.data.vertices]) @ M + [m.m_41, m.m_42, m.m_43]
        p, w = samples(V, T)
        k = kind(tex)
        P.append(p), W.append(w), K.append(np.full(len(p), -1 if k is None else k))
    return (np.concatenate(P), np.concatenate(W), np.concatenate(K)) if P else (np.zeros((0, 3)), np.zeros(0), np.zeros(0, int))


def top(W, K):
    """the material with the most area, or None"""
    by = {k: W[K == k].sum() for k in np.unique(K) if k >= 0}
    return int(max(by, key=by.get)) if by else None


def relabel(d, name):
    """the piece's shapes given their materials; (its main material, how many boxes of each, changed)"""
    P, W, K = surfaces(d)
    named = next((m for m, rx in NAMES if re.search(rx, name)), None)
    if named is not None:
        K = np.full(len(K), named)
    main = named if named is not None else top(W, K)
    if main is None:
        return None, Counter(), False
    n, changed = Counter(), False

    def put(shape, m):
        nonlocal changed
        if int(shape.material) in OUR_MATERIALS and int(shape.material) != m:
            shape.material = m
            changed = True

    for co in (b for b in d.roots[0].tree() if isinstance(b, NifFormat.bhkCollisionObject)):
        shape = co.body.shape if co.body else None
        if not isinstance(shape, (NifFormat.bhkListShape, NifFormat.bhkConvexVerticesShape)):
            continue
        # the box's place: its node's (a door's leaf, a part for the navmesh), then the body's own (T, unused by ours)
        t = co.target.get_transform(d.roots[0]) if co.target is not d.roots[0] else None
        R = np.eye(3) if t is None else np.array([[t.m_11, t.m_12, t.m_13], [t.m_21, t.m_22, t.m_23], [t.m_31, t.m_32, t.m_33]])
        O = np.zeros(3) if t is None else np.array([t.m_41, t.m_42, t.m_43])
        kids = list(shape.sub_shapes) if isinstance(shape, NifFormat.bhkListShape) else [shape]
        own = []
        for s in kids:
            if not isinstance(s, NifFormat.bhkConvexVerticesShape):
                continue
            V = np.array([[v.x, v.y, v.z] for v in s.vertices]) * UNIT @ R + O
            lo, hi = V.min(0) - REACH, V.max(0) + REACH
            into = ((P >= lo) & (P <= hi)).all(1)
            N = np.array([[p.x, p.y, p.z] for p in s.normals])
            if len(N) and into.any():  # within REACH of every face of it: a slanted board's bounding box takes in its neighbours
                N = N @ R
                into[into] = (P[into] @ N.T <= (V @ N.T).max(0) + REACH).all(1)
            m = top(W[into], K[into])
            m = main if m is None else m
            put(s, m)
            n[m] += 1
            own.append(m)
        if isinstance(shape, NifFormat.bhkListShape) and own:
            put(shape, Counter(own).most_common(1)[0][0])
    return main, n, changed


def one(job):
    """one mesh: (its verdict, 1 when it was written, its log row or None, a message or None)"""
    f, dry = job
    d = NifFormat.Data()
    try:
        with open(f, "rb") as h:
            d.read(h)
    except Exception as e:  # noqa: BLE001
        return "unread", 0, None, "havok_material: %s: not read (%s)" % (f.name, e)
    main_, n, changed = relabel(d, f.stem.lower())
    if changed and not dry:
        tmp = f.with_suffix(".tmp")
        with open(tmp, "wb") as h:
            d.write(h)
        tmp.replace(f)  # (a new file: a hard-linked copy elsewhere stays as it was)
    row = "%s\t%s\t%s" % (f.stem, "" if main_ is None else main_, ",".join("%d:%d" % x for x in n.most_common()))
    return WORD[main_] if main_ is not None else "kept", int(bool(changed)), row, None


def main():
    data = Path(sys.argv[1])
    dry = "--dry" in sys.argv
    log = Path(sys.argv[sys.argv.index("--log") + 1]) if "--log" in sys.argv else None
    power = data / "NVWorkshop" / "power.txt"
    machines = {m[1].lower() for m in re.finditer(r"; (\S+)", power.read_text())} if power.exists() else set()
    files = sorted((data / "meshes" / "nvws").glob("*.nif"))
    jobs = [(f, dry) for f in files if f.stem.lower() not in machines]
    count, rows = Counter(machine=len(files) - len(jobs)), []
    with crew.pool(crew.jobs(max(1, min(6, (os.cpu_count() or 2) // 2)))) as pool:  # each mesh by itself: the order of the rows is kept
        for word, written, row, said in pool.imap(one, jobs, chunksize=8):
            count[word] += 1
            count["written"] += written
            if row is not None:
                rows.append(row)
            if said:
                print(said)
    if log:
        log.write_text("\n".join(rows) + "\n")
    print("havok_material: %s%s" % (dict(count), " (dry)" if dry else ""))


if __name__ == "__main__":
    main()
