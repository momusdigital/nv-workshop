#!/usr/bin/env python3
"""build.py: the first-run builder (D9; the creator 21 Dec: QUESTIONS 7a, one Windows program, and 2a, our rulings ship
inside it). Builds everything the mod has from a game, on the player's machine, from the player's own Fallout: New Vegas
and Fallout 4 files and our rulings: the converted pieces (meshes, textures, NVWorkshop.esp), the mod's other records
and every table. Nothing from a game ships.

  python3 build.py --nv-data NV_DATA [--plugins PLUGINS_TXT] --f4-data F4_DATA --rulings RULINGS --out DATA
                   [--work WORK] [--stage] [--jobs N] [--nifpy PYTHON] [--nifpath PATH] [--only STEP,...]

  NV_DATA     New Vegas's Data folder: read only. How a piece looks comes from New Vegas's own archives by name (nv_own.py),
              the settlements and the masters from the player's load order
  PLUGINS_TXT the player's plugins.txt (the load order); without it the masters found, in MASTERS' order
  F4_DATA     Fallout 4's Data folder (Fallout4.esm and its archives)
  RULINGS     our rulings (RULINGS below: ids, classes, numbers and names decided here; they ship with the builder)
  DATA        where the build goes: NVWorkshop.esp, meshes\\nvws, textures\\nvws, Sound\\Voice\\NVWorkshop.esp and the tables in
              NVWorkshop\\. For the player New Vegas's Data folder, or an empty folder their mod manager installs as a mod.
              Everything is built in WORK/Data and checked (check.py) first, then put in whole (install.py)
  WORK        the build, the game-derived steps between and the caches; the player's own, never shipped. Emptied when its key
              (key: the setup's version and scripts, the size and date of every file it reads) isn't this run's; a finished
              build with this run's key is only installed again
  --stage     (labs) builds in DATA itself, checks and stamps it there
  PYTHON      the python with the nif libraries (pyffi, nifgen, numpy, PIL) for the mesh steps; default this one

Steps, in order (T = DATA/NVWorkshop):
  order      WORK/order.txt: the load order (plugins.txt's, files present, the mod's own esp left out)
  extract    WORK/nv_index.jsonl, f4_index.jsonl, f4_cobj.jsonl, f4_misc_components.json (the two masters' records)
  scan       WORK/mojave_refs.jsonl, quest_targets.json, markers.jsonl (settlement_scan.py over the load order)
  junk       WORK/nv_junk_clutter.txt (junk_table.py: every New Vegas junk item's yield through its F4 twin)
  clutter    T/clutter.txt (clutterfile.py: the settlements, their scrappable references, @file lines)
  spawns     T/spawns.txt (spawns.py: hostile spawns kept off in claimed areas, D2)
  attacks    T/attacks.txt (attacks.py: who attacks each settlement, D5)
  pieces     WORK/pieces/*.json (lanes/tools/pieces_index.py: every F4 workshop piece of a recipe in our build menu,
             its model and snap points)
  convert    DATA: meshes, NVWorkshop.esp, T/pieces.tsv, snap.txt, connect.txt; WORK/textures.json (convert_all.py, in parts)
  nvassets   New Vegas's own textures and meshes on the pieces (nv_texindex, nv_retex, the colour maps still named, whose paint
             nv_repaint takes, nv_swap)
  looks      the pieces' textures laid out without stretching, their signs, glass and shading (f4_looks.py)
  textures   the converted textures the finished meshes name; the others go (convert_all.py --textures --finish)
  collision  the pieces' collision: Fallout 4's own shapes (f4_collision.py)
  f4extract  WORK: f4_values.jsonl, lanes10/f4_objects.jsonl, nv_objects.jsonl, frames_pieces/pieces.tsv
  values     WORK/workshop_values.jsonl (lanes/tools/workshop_values.py)
  costs ratings power xp trade stores menu health   T's tables from F4's records for the converted pieces
  snapprops hassnap dropproxy boxes           T's snapping tables (F4 PRPS and nifs; F4's drop proxies; the collision boxes)
  esps       NVWorkshop.esp's other parts: components, settlers, greeting, turrets, outline; the wires'
             meshes; the borders; the build menu's icons and the stat bar's
After them, always: check.py, then T/build.txt (stamp.py), then, but for --stage, install.py.

The load order only decides which file's record of a reference wins (a patch's moved reference); the plugin maps every
id to its file's slot in the running game by name (clutter.txt's @file lines, FileMap), so a load order changed after
the build still reads right. The Windows program round it all: pack.sh,
nvws_setup.py (tools/firstrun/README.md).
"""
import argparse
import contextlib
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import traceback
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
TOOLS = HERE.parent
LANES = TOOLS.parent / "lanes" / "tools"
sys.path[:0] = [str(HERE), str(TOOLS)]
import check  # noqa: E402
import crew  # noqa: E402
import install  # noqa: E402
import nv_own  # noqa: E402
import stamp  # noqa: E402
ESMDUMP = LANES / "esmdump.py"
MASTERS = ["FalloutNV.esm", "DeadMoney.esm", "HonestHearts.esm", "OldWorldBlues.esm", "LonesomeRoad.esm",
           "GunRunnersArsenal.esm", "ClassicPack.esm", "MercenaryPack.esm", "TribalPack.esm", "CaravanPack.esm"]
# our rulings, read from RULINGS into WORK (the builder ships them; tools/firstrun/README.md)
RULINGS = ["wolfhorn_scrap_classes.jsonl", "settlements_scrap_classes.jsonl", "settlements2_scrap_classes.jsonl",
           "nv_attack_lists.jsonl", "nv_pieces.jsonl", "nv_recipes.jsonl", "nv_menu.jsonl", "build_menu.jsonl",
           "nv_produce.jsonl", "piece_ids.tsv"]
STEPS = ["order", "extract", "scan", "junk", "clutter", "spawns", "attacks", "pieces", "convert", "nvassets", "looks", "textures", "collision",
         "f4extract", "values", "costs", "ratings", "power", "xp", "trade", "stores", "menu", "health", "snapprops", "hassnap",
         "dropproxy", "boxes", "materials", "navmesh", "esps", "levers"]
PART = 24  # pieces a converter process takes at a time
F4_OBJECTS = "ACTI,AVIF,CONT,DOOR,FLOR,FURN,LIGH,MSTT,SCOL,STAT,TERM"  # workshop_values.py's input
NV_OBJECTS = "ACTI,CONT,DOOR,FURN,LIGH,MISC,MSTT,STAT,TACT"  # costs.py's New Vegas models


class Log:
    """what the setup says, on the screen and in WORK/setup.log"""

    def __init__(self, path):
        self.screen, self.file = sys.stdout, open(path, "w", encoding="utf-8", errors="replace")

    def write(self, s):
        self.screen.write(s)
        self.file.write(s)

    def flush(self):
        self.screen.flush()
        self.file.flush()


def why(said):
    """what a program's last words mean to a player"""
    if re.search(r"No space left|\[Errno 28\]|WinError (112|39)\b", said):
        return "The disk is full. Make room, then run this again."
    if re.search(r"MemoryError|WinError (1455|8)\b|3221225495|std::bad_alloc", said):
        return "The PC ran out of memory. Close other programs, or run it from a command prompt with --jobs 1."
    itself = re.search(re.escape(crew.ITSELF) + " (.+)", said)
    if itself:
        return itself[1]
    if crew.KILLED in said:
        return ("One of its processes was ended from outside: by a virus scanner, or by Windows because the memory was full. Close other programs, "
                "allow NVWorkshopSetup.exe in the virus scanner, then run it again.")
    last = next((l.strip() for l in reversed(said.splitlines()) if l.strip()), "it ended without a word")
    return last if "Traceback" not in said else "a fault in the setup (%s)" % last


AGAIN = "Run it again. If it stops at the same place, delete the folder %s and run it once more: then it starts from nothing."


def stopped(step, said, log):
    sys.exit("The setup stopped at the step \"%s\": %s\nNothing was put into the game. %s\nIf that doesn't help, report it with this file: %s" %
             (step, why(said), AGAIN % log.parent, log))


def run(cmd, out=None, env=None):
    """a step's program; its words go where ours go (Failed: it ended with an error)"""
    print("  $ " + " ".join(str(c) for c in cmd) + (" > %s" % out if out else ""), flush=True)
    with open(out, "w") if out else contextlib.nullcontext(subprocess.PIPE) as f:
        p = subprocess.Popen([str(c) for c in cmd], stdout=f, stderr=subprocess.PIPE if out else subprocess.STDOUT, text=True, encoding="utf-8",
                             errors="replace", env=dict(os.environ, PYTHONUNBUFFERED="1", **(env or {})))
        said = []
        for l in p.stderr if out else p.stdout:
            print(l, end="", flush=True)
            said = said[-60:] + [l]
    if p.wait():
        raise Failed(ended("".join(said), p.returncode))


def ended(said, code):
    """what a program that ended with an error said last. A killed one says nothing about it: Linux gives it a code below 0; packed, our own
    programs end with crew.OWN after an error (nvws_setup.py), so any other code is a stranger's"""
    return said + ("%s (code %d)\n" % (crew.KILLED, code) if code < 0 or getattr(sys, "frozen", False) and code != crew.OWN else "")


class Failed(Exception):
    """a step's program ended with an error; what it said last"""


def load_order(nv, plugins):
    """the player's files in load order: plugins.txt's lines that name a file in Data ('*' active marks dropped),
    FalloutNV.esm first; without plugins.txt the masters found. The mod's own esp is left out (its ids are FE)."""
    names, away = [], []
    if plugins and Path(plugins).exists():
        there = {p.name.lower(): p.name for p in Path(nv).iterdir()}
        for l in Path(plugins).read_bytes().splitlines():
            l = l.strip().lstrip(b"*")
            # in the PC's own code page, as the game writes it; some mod managers write UTF-8
            n = next((there[n.lower()] for n in (nv_own.ansi(l), l.decode("utf-8-sig", "replace")) if n.lower() in there), "")
            if n and not l.startswith(b"#") and n.lower() != "nvworkshop.esp":
                names.append(n)
            elif l and not n and not l.startswith(b"#"):
                away.append(nv_own.ansi(l))
        if away:
            print("  %d files of %s aren't in %s and don't count (%s). With Mod Organizer 2, run this program from inside it." %
                  (len(away), plugins, nv, ", ".join(away[:3]) + (", ..." if len(away) > 3 else "")))
    else:
        names = [n for n in MASTERS if (Path(nv) / n).exists()]
    names = [n for n in names if n.lower() != "falloutnv.esm"]
    # masters first: plugins.txt isn't the game's order (that is the files' dates), and a file listed before its master, or
    # whose master isn't there, stopped the scan with a traceback (the review, 21 Dec)
    have, out, at = {n.lower(): n for n in names}, ["FalloutNV.esm"], {"falloutnv.esm": True}

    def add(n):
        if n.lower() in at:
            return at[n.lower()]
        at[n.lower()] = False  # (a loop of masters: not loadable)
        for m in masters_of(Path(nv) / n):
            if m.lower() not in have and m.lower() not in at or not (at.get(m.lower()) or m.lower() in have and add(have[m.lower()])):
                print("  %s left out: its master %s isn't in the load order" % (n, m))
                return False
        at[n.lower()] = True
        out.append(n)
        return True
    for n in names:
        add(n)
    return out


def masters_of(path):
    """a plugin's MAST names, from its TES4 header"""
    with open(path, "rb") as f:
        h = f.read(24)
        if h[:4] != b"TES4":
            return []
        d = f.read(struct.unpack_from("<I", h, 4)[0])
    return [nv_own.ansi(v.rstrip(b"\0")) for t, v in _subs(d) if t == "MAST"]


# ---- Fallout4.esm's MISC and CMPO (f4_misc_components.json), stdlib only
def _subs(d):
    o, out, big = 0, [], None
    while o + 6 <= len(d):
        t = d[o:o + 4].decode("latin1")
        n = struct.unpack_from("<H", d, o + 4)[0]
        if t == "XXXX":
            big = struct.unpack_from("<I", d, o + 6)[0]
            o += 6 + n
            continue
        if big is not None:
            n, big = big, None
        out.append((t, d[o + 6:o + 6 + n]))
        o += 6 + n
    return out


def _records(b, want):
    o = 24 + struct.unpack_from("<I", b, 4)[0]
    stack = [len(b)]
    while o < len(b):
        while stack and o >= stack[-1]:
            stack.pop()
        t = b[o:o + 4]
        size = struct.unpack_from("<I", b, o + 4)[0]
        if t == b"GRUP":
            stack.append(o + size)
            o += 24
            continue
        if t.decode("latin1") in want:
            flags, fid = struct.unpack_from("<II", b, o + 8)
            d = b[o + 24:o + 24 + size]
            if flags & 0x40000:
                try:
                    d = zlib.decompress(d[4:])
                except zlib.error:
                    d = b""
            yield t.decode("latin1"), fid, d
        o += 24 + size


def f4_misc(esm, out):
    b = Path(esm).read_bytes()
    z = lambda v: v.split(b"\0")[0].decode("cp1252", "replace")
    misc, cmpo = [], {}
    for t, fid, d in _records(b, ("MISC", "CMPO")):
        s = dict(_subs(d))
        if t == "MISC":
            r = {"id": "%08X" % fid, "e": z(s.get("EDID", b""))}
            if "MODL" in s:
                r["model"] = z(s["MODL"])
            if len(s.get("DATA", b"")) >= 8:
                r["val"], r["wt"] = struct.unpack_from("<if", s["DATA"])
            cv = s.get("CVPA", b"")
            r["cvpa"] = [["%08X" % struct.unpack_from("<I", cv, i)[0], struct.unpack_from("<I", cv, i + 4)[0]]
                         for i in range(0, len(cv) - 7, 8)]
            misc.append(r)
        else:
            r = {"id": "%08X" % fid, "e": z(s.get("EDID", b""))}
            if len(s.get("MNAM", b"")) >= 4:
                r["scrap"] = "%08X" % struct.unpack_from("<I", s["MNAM"])[0]
            cmpo[r["id"]] = r
    Path(out).write_text(json.dumps({"MISC": misc, "CMPO": cmpo}))
    print("  f4_misc_components.json: %d MISC, %d CMPO" % (len(misc), len(cmpo)))


def key(nv, f4, rulings, order):
    """what this build is made from: the setup's version and scripts, our rulings, and the size and date of each file read"""
    out = ["setup %s data %d" % stamp.versions(), *order]
    for p in sorted([*TOOLS.glob("*.py"), *HERE.glob("*.py"), *LANES.glob("*.py"), TOOLS.parent / "NV_SWAPS.tsv", TOOLS.parent / "kept_textures.tsv", *(Path(rulings) / r for r in RULINGS)]):
        out.append("%s %s" % (p.name, hashlib.md5(p.read_bytes()).hexdigest()))
    for folder, names in ((nv, [*order, *nv_own.LOOKS, *nv_own.VOICES]), (f4, ["Fallout4.esm", *nv_own.F4])):
        have = {p.name.lower(): p.stat() for p in Path(folder).iterdir()}
        out += ["%s %d %d" % (n, have[n.lower()].st_size, have[n.lower()].st_mtime_ns) for n in names if n.lower() in have]
    return "\n".join(out) + "\n"


def main(first=None):
    """first: what else to look at before the build, once no other setup works in these folders and Data is whole"""
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[1])
    ap.add_argument("--nv-data", required=True)
    ap.add_argument("--plugins")
    ap.add_argument("--f4-data", required=True)
    ap.add_argument("--rulings", required=True)
    ap.add_argument("--out", required=True, help="the folder the build goes into")
    ap.add_argument("--work")
    ap.add_argument("--stage", action="store_true", help="build in DATA itself (labs)")
    ap.add_argument("--jobs", type=int, default=4, help="converter parts run at once")
    ap.add_argument("--nifpy", default=sys.executable)
    ap.add_argument("--nifpath", default="", help="PYTHONPATH for --nifpy (the nif libraries)")
    ap.add_argument("--only", help="comma-separated steps (default: all, in order)")
    a = ap.parse_args()
    nv, f4, R, OUT = Path(a.nv_data), Path(a.f4_data), Path(a.rulings), Path(a.out)
    W = Path(a.work) if a.work else OUT.parent / "nvws-work"
    for d in (OUT, nv, f4, R):  # WORK is emptied when its key changes
        if d.resolve() == W.resolve() or W.resolve() in d.resolve().parents:
            sys.exit("%s is inside the work folder %s, which is emptied: give --work another folder" % (d, W))
    W.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    held, said = [], None
    try:
        for d in dict.fromkeys((W.resolve(), OUT.resolve())):
            held.append(install.hold(d))
        install.recover(OUT)  # before anything can end this: Data may be half changed, and the room for it is taken twice
        if first:
            first()
        build(a, nv, f4, R, OUT, W)
    except BaseException as e:
        said = str(e.code) if isinstance(e, SystemExit) else traceback.format_exc()
        raise
    finally:
        if isinstance(sys.stdout, Log):
            log, sys.stdout = sys.stdout.file, sys.stdout.screen
            log.write("\n%s\n" % said if said else "")
            log.close()
        for f in held:
            install.release(f)


def build(a, nv, f4, R, OUT, W):
    D = OUT if a.stage else W / "Data"
    T = D / "NVWorkshop"
    steps = a.only.split(",") if a.only else STEPS
    unknown = [s for s in steps if s not in STEPS]
    if unknown:
        sys.exit("unknown steps: %s (steps: %s)" % (", ".join(unknown), " ".join(STEPS)))
    py, nifpy = sys.executable, a.nifpy
    pieces = T / "pieces.tsv"
    # PYTHONHASHSEED: pyffi writes a nif's strings in a set's order, so without it two builds' nifs hold the same blocks
    # with their header strings in another order (21 Dec: all 650 that differed from the lab's)
    env = {"NVWS_DATA": str(W), "NVWS_NV": str(nv), "NVWS_ORDER": str(W / "order.txt"), "F4DATA": str(f4),
           "NVWS_ICON_CACHE": str(W / "icons"), "PYTHONHASHSEED": "0"}
    os.environ["NVWS_NV"] = str(nv)
    nifenv = dict(env, PYTHONPATH=os.pathsep.join(p for p in (a.nifpath, os.environ.get("PYTHONPATH", "")) if p))
    order_txt = W / "order.txt"
    for arcs in (nv_own.Data(nv), nv_own.Data(nv, nv_own.VOICES), nv_own.F4Data(f4)):  # a missing or damaged archive stops it here
        del arcs
    if not a.only:
        k = key(nv, f4, R, load_order(nv, a.plugins))
        if not (W / "key.txt").exists() or (W / "key.txt").read_text(encoding="utf-8", errors="surrogateescape") != k:
            if any(p.name != install.LOCK for p in W.iterdir()) and not (W / "key.txt").exists() and not (W / "order.txt").exists():
                sys.exit("%s has other things in it: give --work a new or an empty folder" % W)
            # another version's, or from files that have changed since. The two files the folder is known by go last: stopped before that,
            # the next run goes on with it
            for p in sorted(W.iterdir(), key=lambda p: p.name in ("key.txt", "order.txt")):
                if p.name != install.LOCK:
                    install.wipe(p)
            (W / "key.txt").write_text(k, encoding="utf-8", errors="surrogateescape")
        elif not a.stage and stamp.read(D / stamp.STAMP) and not stamp.differs(D, stamp.read(D / stamp.STAMP)):
            print("Everything is built already, from these same files.", flush=True)
            install.install(D, OUT)
            return
        for d in stamp.OWN:
            if (D / d).exists():
                install.wipe(D / d)
        (D / stamp.ESP).unlink(missing_ok=True)
    sys.stdout = Log(W / "setup.log")
    T.mkdir(parents=True, exist_ok=True)
    (D / stamp.STAMP).unlink(missing_ok=True)
    for r in RULINGS:  # our rulings, beside the game-derived steps they meet
        shutil.copy(R / r, W / r)
    began = [None, 0.0, 0.0]

    def report(step=None):
        """how long the last step took: on the clock, and (not on Windows) of the processors"""
        now, t = time.time(), os.times()
        cpu = t.user + t.system + t.children_user + t.children_system
        if began[0]:
            print("  -- %s: %.0f s%s" % (began[0], now - began[1], " (processors %.0f s)" % (cpu - began[2]) if t.children_user else ""), flush=True)
        began[:] = [step, now, cpu]
    try:
        for step in STEPS:
            if step not in steps:
                continue
            report(step)
            print("== %s" % step, flush=True)
            if step == "order":
                order = load_order(nv, a.plugins)
                order_txt.write_text("\n".join(order) + "\n", encoding="utf-8", errors="surrogateescape")
                print("  %d files: %s" % (len(order), ", ".join(order)))
            elif step == "extract":
                run([py, ESMDUMP, nv / "FalloutNV.esm", "index"], W / "nv_index.jsonl")
                run([py, ESMDUMP, f4 / "Fallout4.esm", "index"], W / "f4_index.jsonl")
                run([py, ESMDUMP, f4 / "Fallout4.esm", "cobj"], W / "f4_cobj.jsonl")
                f4_misc(f4 / "Fallout4.esm", W / "f4_misc_components.json")
            elif step == "scan":
                files = [nv / n for n in nv_own.order(order_txt)]
                run([py, TOOLS / "settlement_scan.py", "--out", W] + files)
            elif step == "junk":
                run([py, TOOLS / "junk_table.py", "--esm", nv, "--data", W, "--order", order_txt])
            elif step == "clutter":
                run([py, TOOLS / "clutterfile.py", "--files", order_txt, T / "clutter.txt"], env=env)
            elif step == "spawns":
                run([py, TOOLS / "spawns.py", T / "clutter.txt", W / "mojave_refs.jsonl", nv / "FalloutNV.esm"],
                    T / "spawns.txt")
            elif step == "attacks":
                run([py, TOOLS / "attacks.py", W], T / "attacks.txt")
            # ---- the pieces: Fallout 4's workshop pieces converted from the player's own F4
            elif step == "pieces":
                shutil.rmtree(W / "pieces", ignore_errors=True)
                run([nifpy, LANES / "pieces_index.py", W / "pieces"], env=nifenv)
            elif step == "convert":
                n = len(list((W / "pieces").glob("*.json")))
                if not n:
                    sys.exit("no pieces to convert in %s (the pieces step's log says why)" % (W / "pieces"))
                for old in W.glob("part_*.json"):
                    old.unlink()
                # more parts than run at once: the prefabs, a few pieces long, take as long as fifty others
                parts, running = [(i, min(n, i + PART)) for i in range(0, n, PART)], []
                while parts or running:
                    while parts and len(running) < max(1, a.jobs):
                        i, j = parts.pop(0)
                        cmd = [str(c) for c in (nifpy, TOOLS / "convert_all.py", D, W / "pieces", "--range", i, j)]
                        log = open(W / ("convert_%d.log" % i), "w")
                        running.append(subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, env=dict(os.environ, **nifenv)))
                        log.close()
                    time.sleep(0.5)
                    for p in running:
                        if p.poll() is not None and (p.returncode or not (W / ("part_%04d.json" % int(p.args[-2]))).exists()):
                            for q in running:  # (the others' work is for nothing now)
                                q.kill()
                                q.wait()
                            raise Failed(ended((W / ("convert_%s.log" % p.args[-2])).read_text(errors="replace"), p.returncode))
                    running = [p for p in running if p.returncode is None]
                run([nifpy, TOOLS / "convert_all.py", D, W / "pieces", "--merge"], W / "convert_merge.log", env=nifenv)
                print("  " + (W / "convert_merge.log").read_text().strip().splitlines()[-1])
            elif step == "nvassets":  # New Vegas's own textures and meshes (NV_DATA's BSAs)
                ti = W / "nv_texindex.tsv"
                if not ti.exists() or not ti.stat().st_size:
                    run([nifpy, TOOLS / "nv_texindex.py", nv, ti], env=nifenv)
                run([nifpy, TOOLS / "nv_retex.py", D, nv, ti, "--jobs", a.jobs], env=nifenv)
                run([nifpy, TOOLS / "convert_all.py", D, W / "pieces", "--textures", "--jobs", a.jobs], env=nifenv)
                run([nifpy, TOOLS / "nv_repaint.py", D, nv, ti, "--jobs", a.jobs, "--log", W / "repaint.tsv"], env=nifenv)
                run([nifpy, TOOLS / "nv_swap.py", D, nv], env=nifenv)
            elif step == "looks":  # after nvassets: what those passes and the converter lose of a piece's look
                run([nifpy, TOOLS / "f4_looks.py", D, nv, W / "nv_texindex.tsv", "--jobs", a.jobs, "--cache", W / "f4cache"], env=nifenv)
            elif step == "textures":  # the meshes name their last ones now
                run([nifpy, TOOLS / "convert_all.py", D, W / "pieces", "--textures", "--finish", "--jobs", a.jobs], env=nifenv)
            elif step == "collision":  # before dropproxy, boxes (and materials): they read it
                run([nifpy, TOOLS / "f4_collision.py", D, nv, "--jobs", a.jobs, "--cache", W / "f4cache"], env=nifenv)
            # ---- the tables from Fallout 4's records, for the converted pieces
            elif step == "navmesh":  # where people walk on a piece and what it cuts: Fallout 4's own (ws_navbuild.inc)
                run([nifpy, TOOLS / "gen_navmesh.py", D, f4 / "Fallout4.esm", "--jobs", a.jobs], env=nifenv)
            elif step == "f4extract":
                run([py, ESMDUMP, f4 / "Fallout4.esm", "values"], W / "f4_values.jsonl")
                (W / "lanes10").mkdir(exist_ok=True)
                run([py, ESMDUMP, f4 / "Fallout4.esm", "objects", F4_OBJECTS], W / "lanes10" / "f4_objects.jsonl")
                run([py, ESMDUMP, nv / "FalloutNV.esm", "objects", NV_OBJECTS], W / "lanes10" / "nv_objects.jsonl")
                (W / "frames_pieces").mkdir(exist_ok=True)
                shutil.copy(pieces, W / "frames_pieces" / "pieces.tsv")
            elif step == "values":
                run([py, LANES / "workshop_values.py"], env=env)
            elif step == "costs":
                run([py, TOOLS / "costs.py", "--data", W, "--pieces", pieces, "--out", T / "costs.txt"], env=env)
            elif step == "ratings":
                run([py, TOOLS / "ratings.py", "--data", W, "--out", T / "ratings.txt"])
            elif step == "power":
                run([py, TOOLS / "powerfile.py", T / "power.txt"], env=env)
            elif step == "xp":
                run([py, TOOLS / "xpfile.py", T / "xp.txt"], env=env)
            elif step == "trade":
                run([py, TOOLS / "tradefile.py", "--data", W, "--out", T / "trade.txt"])
            elif step == "stores":
                for t in ("ratings.txt", "costs.txt"):
                    shutil.copy(T / t, W / t)
                run([py, TOOLS / "stores.py", "--data", W, "--esm", nv / "FalloutNV.esm", "--out", T / "stores.txt"])
            elif step == "menu":
                run([py, TOOLS / "menu_tsv.py", W / "build_menu.jsonl", T / "menu.tsv", pieces])
            elif step == "health":  # what hits do to crops, generators, water and shops (ws_health.inc)
                run([py, TOOLS / "health.py", f4 / "Fallout4.esm", pieces, T / "health.txt"])
            elif step in ("snapprops", "hassnap"):  # they take the NVWorkshop folder (pieces.tsv in, their table out)
                run([nifpy, TOOLS / ("gen_%s.py" % step), str(T) + os.sep], env=nifenv)
            elif step == "boxes":
                run([nifpy, TOOLS / "gen_boxes.py", D, "--jobs", a.jobs], env=nifenv)
            elif step == "materials":  # each collision box's own material: after nvassets (the paint) and power (the machines)
                run([nifpy, TOOLS / "havok_material.py", D, "--jobs", a.jobs], env=nifenv)
            elif step == "dropproxy":  # takes the Data folder
                run([nifpy, TOOLS / "gen_dropproxy.py", str(D) + os.sep], env=nifenv)
            elif step == "levers":  # last on the meshes: a switch's moving parts out of its shape, and how they move
                run([nifpy, TOOLS / "lever_nif.py", D, f4], env=nifenv)
            elif step == "esps":
                run([py, TOOLS / "containers_esp.py", D], env=env)
                run([py, TOOLS / "use_esp.py", D], env=env)
                run([py, TOOLS / "components_esp.py", D], env=env)
                run([py, TOOLS / "settlers_esp.py", D], env=env)
                run([py, LANES / "greeting_esp.py", D], env=env)
                run([py, TOOLS / "people_esp.py", D], env=env)
                run([py, TOOLS / "raidquest_esp.py", D], env=env)
                run([py, TOOLS / "turrets_esp.py", D], env=env)
                run([py, TOOLS / "outline_esp.py", D], env=env)
                run([nifpy, TOOLS / "devices_esp.py", D], env=nifenv)
                run([nifpy, TOOLS / "racks_esp.py", D], env=nifenv)
                run([nifpy, TOOLS / "wiremesh.py", D], env=nifenv)
                run([nifpy, TOOLS / "border_esp.py", D], env=nifenv)
                run([nifpy, TOOLS / "ghost_esp.py", D, "--jobs", a.jobs], env=nifenv)  # after every piece and turret has its record
                run([nifpy, TOOLS / "icons.py", D, "--jobs", a.jobs], env=nifenv)
                run([nifpy, TOOLS / "stat_icons.py", f4, D], env=nifenv)
    except Failed as e:
        stopped(began[0], str(e), W / "setup.log")
    except OSError:  # (a disk that filled up under one of our own files)
        stopped(began[0], traceback.format_exc(), W / "setup.log")
    report("check")
    bad = check.problems(D, W / "pieces")
    if bad:
        sys.exit("The build isn't whole%s:\n  %s%s\n%s\nThe whole log: %s" % ("" if a.stage else ", so nothing was put into %s" % OUT, "\n  ".join(bad[:20]),
                                                                          "\n  and %d more" % (len(bad) - 20) if len(bad) > 20 else "", AGAIN % W, W / "setup.log"))
    (D / stamp.STAMP).write_text(stamp.text(D), encoding="utf-8")
    report("install")
    if not a.stage:
        install.install(D, OUT)
    report()
    print("done: %s" % OUT)


if __name__ == "__main__":
    main()
