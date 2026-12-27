#!/usr/bin/env python3
"""nvws_setup.py: the first-run program (D9; the creator 21 Dec: QUESTIONS 7a, one Windows program; 2a, our rulings ship
inside it). Packed by pack.sh into NVWorkshopSetup.exe: Python, its libraries, our tools and rulings in one file.

  NVWorkshopSetup.exe                  finds New Vegas and Fallout 4 (the registry's install paths, every Steam
                                       library, GOG, Epic; elsewhere, give the folders), asks which when there are two copies of
                                       one, and where the build goes (Enter: New Vegas's Data folder); waits for Enter at the
                                       end (a double-click's window stays open)
  NVWorkshopSetup.exe --nv-data D --f4-data D [--plugins P] [--out D] [--work D] [--jobs N] [--only STEPS] [--stage]
                                       the same with the folders given (build.py's options); nothing is asked
  NVWorkshopSetup.exe SCRIPT.py ARGS   one of our tools, as `python SCRIPT.py ARGS` would run it: build.py starts each
                                       step this way (sys.executable is this program when packed)

Like Python on Linux, where the tables were made and checked: text is UTF-8 and lines end in \\n (the plugin's readers
were written against those files; Windows' defaults would be cp1252 and \\r\\n).
"""
import builtins
import contextlib
import io
import os
import sys
import types
import warnings
from pathlib import Path

FROZEN = getattr(sys, "frozen", False)
# the packed layout (pack.sh): nvws/tools, nvws/lanes/tools, nvws/f4conv, nvws/deps (pyffi, nifgen), nvws/rulings,
# nvws/NV_SWAPS.tsv; from the source tree: setup with the shared converter beside it
BASE = Path(getattr(sys, "_MEIPASS", "")) / "nvws" if FROZEN else Path(__file__).resolve().parents[2]
F4CONV = BASE / "f4conv" if FROZEN else BASE / "f4conv"
DEPS = BASE / "deps" if FROZEN else BASE / "deps"
RULINGS = BASE / "rulings" if FROZEN else Path(os.environ.get("NVWS_RULINGS", "rulings"))


def linux_text():
    """text files written with \\n and UTF-8 unless a tool says otherwise (it does for cp1252 tables)"""
    real = io.open

    def open_(file, mode="r", buffering=-1, encoding=None, errors=None, newline=None, closefd=True, opener=None):
        if "b" not in mode:
            if newline is None and any(c in mode for c in "wax+"):
                newline = "\n"
            if encoding in (None, "locale"):  # "locale": what Path.read_text/write_text pass for None
                encoding = "utf-8"
        return real(file, mode, buffering, encoding, errors, newline, closefd, opener)

    builtins.open = io.open = open_
    for s in (sys.stdout, sys.stderr):
        try:
            s.reconfigure(encoding="utf-8", errors="replace", newline="\n", line_buffering=True)  # (a step's lines go through build.py)
        except (AttributeError, ValueError):
            pass


def pool_worker():
    """A tool's multiprocessing worker (icons.py's Pool). In a packed exe a worker is this exe started again with
    --multiprocessing-fork: without this it ran main(), found no --nv-data, quit, and the Pool started another, for ever
    (21 Dec, under Wine: 612,193 times in 12 hours). The worker's jobs name the tool's functions as __main__.draw, so the
    tool (NVWS_TOOL, set by run_tool) is loaded as __main__ first. What it sends back of the tool's own classes names them by
    __mp_main__, as in Python's own workers: another name isn't known to the tool, and it waits for ever (25 Dec, nv_repaint.py)."""
    if not (FROZEN and "--multiprocessing-fork" in sys.argv):
        return
    import importlib.util
    import multiprocessing
    linux_text()
    warnings.simplefilter("ignore", SyntaxWarning)
    script = os.environ.get("NVWS_TOOL")
    if script:
        sys.path[:0] = [str(Path(script).resolve().parent), str(DEPS), str(F4CONV)]
        spec = importlib.util.spec_from_file_location("__mp_main__", script)
        mod = importlib.util.module_from_spec(spec)
        sys.modules["__main__"] = sys.modules["__mp_main__"] = mod
        spec.loader.exec_module(mod)
    multiprocessing.freeze_support()  # runs the worker and exits


def run_tool(script, args):
    sys.argv = [script] + args
    os.environ["NVWS_TOOL"] = str(script)  # its Pool's workers load it (pool_worker)
    # as `python script` with PYTHONPATH=deps:f4conv (their own inserts come first)
    sys.path[:0] = [str(Path(script).resolve().parent), str(DEPS), str(F4CONV)]
    os.environ.setdefault("NVWS_F4CONV", str(F4CONV))
    warnings.simplefilter("ignore", SyntaxWarning)  # (pyffi's texts: nothing a player should read)
    main = types.ModuleType("__main__")
    main.__file__ = str(script)
    sys.modules["__main__"] = sys.modules["__mp_main__"] = main  # (pool_worker)
    try:
        exec(compile(Path(script).read_bytes(), str(script), "exec"), main.__dict__)
        return 0
    except SystemExit as e:
        if not e.code:
            return 0
        if not isinstance(e.code, int):
            print(e.code, file=sys.stderr)
    except Exception:  # noqa: BLE001
        import traceback
        traceback.print_exc()
    return 3  # an error of its own: crew.OWN


def reg(path, name):
    try:
        import winreg
    except ImportError:
        return None
    for root in (winreg.HKEY_LOCAL_MACHINE, winreg.HKEY_CURRENT_USER):
        for view in (winreg.KEY_WOW64_32KEY, winreg.KEY_WOW64_64KEY):
            try:
                with winreg.OpenKey(root, path, 0, winreg.KEY_READ | view) as k:
                    return winreg.QueryValueEx(k, name)[0]
            except OSError:
                pass
    return None


def steam_libraries():
    steam = reg(r"Software\Valve\Steam", "SteamPath") or reg(r"SOFTWARE\Valve\Steam", "InstallPath")
    libs = [Path(steam)] if steam else []
    vdf = Path(steam) / "steamapps" / "libraryfolders.vdf" if steam else None
    if vdf and vdf.exists():  # UTF-8 on every PC; before 2021 a library's line was "1" "D:\\\\Games"
        import re
        libs += [Path(p.replace("\\\\", "\\")) for p in re.findall(r'"(?:path|\d+)"\s+"([^"]*[\\/][^"]*)"', vdf.read_bytes().decode("utf-8", "replace"))]
    return libs


def gog_and_epic():
    """every game folder GOG (SOFTWARE\\GOG.com\\Games\\<id>, "path") and Epic (its launcher's manifests) installed"""
    out = []
    try:
        import winreg
        for view in (winreg.KEY_WOW64_32KEY, winreg.KEY_WOW64_64KEY):
            try:
                with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\GOG.com\Games", 0, winreg.KEY_READ | view) as k:
                    ids = [winreg.EnumKey(k, i) for i in range(winreg.QueryInfoKey(k)[0])]
            except OSError:
                continue
            out += [Path(p) for p in (reg("SOFTWARE\\GOG.com\\Games\\" + i, "path") for i in ids) if p]
    except ImportError:
        pass
    import json
    items = Path(os.environ.get("ProgramData", r"C:\ProgramData")) / "Epic" / "EpicGamesLauncher" / "Data" / "Manifests"
    for f in items.glob("*.item") if items.is_dir() else ():
        try:
            out.append(Path(json.loads(f.read_text(encoding="utf-8"))["InstallLocation"]))
        except (OSError, ValueError, KeyError):
            pass
    return out + [d for g in out for d in sorted(g.glob("Fallout New Vegas *"))]  # (Epic: a folder for each language)


NEED_MB = {"--out": 700, "--work": 1200, "": 200}  # what a build writes there, rounded up; "": the tools' passing files (TEMP)


def folders(args):
    import tempfile
    return [(opt, Path(args[args.index(opt) + 1] if opt else tempfile.gettempdir())) for opt in NEED_MB]


def check_folders(args):
    """a folder Windows won't let us write to, said before the build and not twenty minutes into it"""
    for _opt, d in folders(args):
        try:
            d.mkdir(parents=True, exist_ok=True)
            probe = d / ("nvws_setup%d.tmp" % os.getpid())
            probe.write_text("x")
            probe.unlink()
        except OSError as e:
            sys.exit("Can't write to %s (%s).\nIf the game is under Program Files, right-click this program and choose "
                     "Run as administrator." % (d, e.strerror or e))


def check_room(args):
    """a full disk, said before the build too. With the folders held: another setup's work would be counted wrongly"""
    import shutil
    need = {}
    for opt, d in folders(args):
        mb = NEED_MB[opt]
        if opt == "--work":  # what an earlier run left there is used again, or deleted first
            mb = max(0, mb - sum(p.stat().st_size for p in d.rglob("*") if p.is_file()) // 2**20)
        dev = os.stat(d).st_dev
        need[dev] = (need.get(dev, (0, d))[0] + mb, d)
    for mb, d in need.values():
        free = shutil.disk_usage(d).free // 2**20
        if free < mb:
            sys.exit("Not enough room on the disk of %s: %d MB free, the build needs %d MB." % (d, free, mb))


def data_of(folder, master):
    """a game's Data folder, from it or from the game's own folder; None when MASTER is in neither"""
    return next((d for d in (folder, folder / "Data") if (d / master).is_file()), None)


def find_games(folder, master, keys):
    """every Data folder of a game on this PC: the registry's install path (Bethesda's key), each Steam library, GOG, Epic"""
    seen = []
    for path, name in keys:
        v = reg(path, name)
        if v:
            seen.append(Path(v))
    seen += [lib / "steamapps" / "common" / folder for lib in steam_libraries()]
    seen += gog_and_epic()
    found = {}
    for g in seen:
        d = data_of(g, master)
        if d:
            found.setdefault(os.path.normcase(os.path.realpath(d)), d)
    return list(found.values())


def ask(text):
    try:
        return input(text).strip().strip('"')
    except EOFError:
        return ""


def game(name, master, found, option, example, asked):
    """the one copy of a game, or the one the player picks or types"""
    while not found and asked:
        d = ask("%s wasn't found. Type the folder it is in, like D:\\Games\\%s\n(or press Enter to stop): " % (name, example))
        if not d:
            sys.exit("%s is needed." % name)
        found = [f for f in [data_of(Path(d), master)] if f]
        if not found:
            print("There is no %s in %s or in a Data folder there." % (master, d))
    if not found:
        sys.exit('%s wasn\'t found: run this from a command prompt with %s "...\\%s\\Data"' % (name, option, example))
    if len(found) == 1:
        return found[0]
    print("There are %d copies of %s here:" % (len(found), name))
    for i, d in enumerate(found, 1):
        print("  %d  %s" % (i, d))
    if not asked:
        print("Using the first, %s. For another: %s" % (found[0], option))
        return found[0]
    while True:
        n = ask("Which one do you play? (1 to %d) " % len(found)) or "1"
        if n.isdigit() and 1 <= int(n) <= len(found):
            return found[int(n) - 1]


def half(args):
    """what to say when the setup ended in the middle of putting the new files in (or an earlier one did), else nothing"""
    a = dict(zip(args, args[1:]))
    n = Path(a.get("--out") or a.get("--nv-data") or "") / "NVWorkshop.new"
    if not (n / "swap.txt").exists() or not (n / "build.txt").exists():
        return ""
    return "%s is half changed: some of the pieces are out of it. Run the setup again before you play: it puts that right first." % n.parent


@contextlib.contextmanager
def no_pause():
    """while it builds, a click into its window doesn't stop it: Windows' QuickEdit holds a program until Enter. Before and after, text
    can be marked and pasted as ever"""
    if sys.platform != "win32":
        yield
        return
    import ctypes
    k, mode = ctypes.WinDLL("kernel32"), ctypes.c_uint32()
    k.GetStdHandle.restype = ctypes.c_void_p
    keys = ctypes.c_void_p(k.GetStdHandle(-10))
    there = k.GetConsoleMode(keys, ctypes.byref(mode))  # (not when its input is a file)
    if there:
        k.SetConsoleMode(keys, mode.value & ~0x40 | 0x80)  # QuickEdit off; 0x80: that bit counts
    try:
        yield
    finally:
        if there:
            k.SetConsoleMode(keys, mode.value)


def main():
    if len(sys.argv) > 1 and sys.argv[1].lower().endswith(".py"):
        linux_text()
        return run_tool(sys.argv[1], sys.argv[2:])
    linux_text()
    os.environ.setdefault("NVWS_F4CONV", str(F4CONV))  # (build.py opens the archives itself, before any step)
    sys.path.insert(0, str(BASE / "tools" / "firstrun"))
    import build  # noqa: E402  (tools/firstrun/build.py: the steps)
    args = sys.argv[1:]
    asked = not args  # a double-click: say what was found, keep the window open at the end
    code = 0
    try:  # the finding too: "not found" closed the window before anyone could read it (the review, 21 Dec)
        for name, master, option, folder in (("Fallout: New Vegas", "FalloutNV.esm", "--nv-data", "Fallout New Vegas"),
                                             ("Fallout 4", "Fallout4.esm", "--f4-data", "Fallout 4")):
            if option not in args:
                found = find_games(folder, master, [("SOFTWARE\\Bethesda Softworks\\" + master[:-4], "Installed Path")])
                args += [option, str(game(name, master, found, option, folder, asked))]
                continue
            i = args.index(option) + 1
            d = data_of(Path(args[i]), master)
            if not d:
                sys.exit("There is no %s in %s. %s takes %s's Data folder, like \"D:\\Games\\%s\\Data\"." % (master, args[i], option, name, folder))
            args[i] = str(d)
        nv = Path(args[args.index("--nv-data") + 1])
        if "--plugins" not in args:
            p = Path(os.environ.get("LOCALAPPDATA", "")) / "FalloutNV" / "plugins.txt"
            if p.exists():
                args += ["--plugins", str(p)]
        if "--out" not in args:
            print("New Vegas: %s\nFallout 4: %s" % (nv, args[args.index("--f4-data") + 1]))
            out = asked and ask("\nPress Enter to put NV Workshop's pieces into New Vegas's Data folder.\nWith Mod Organizer 2, type a new folder "
                                "inside its mods folder instead, the whole path, like D:\\MO2\\mods\\NV Workshop pieces\n(for an update the same one again; "
                                "README, Mod managers).\n> ")
            while out and not Path(out).is_absolute():
                out = ask("The whole path, please, like D:\\MO2\\mods\\NV Workshop pieces, or Enter for the Data folder: ")
            args += ["--out", str(data_of(Path(out), "FalloutNV.esm") or out) if out else str(nv)]
        if "--work" not in args:
            args += ["--work", str(Path(os.environ.get("LOCALAPPDATA", str(Path.home()))) / "NVWorkshop" / "work")]
        if "--rulings" not in args:
            args += ["--rulings", str(RULINGS)]
        if "--jobs" not in args:
            args += ["--jobs", str(max(1, min(4, (os.cpu_count() or 2) // 2)))]
        check_folders(args)
        print("NV Workshop first-run build: %s" % " ".join('"%s"' % a if " " in a else a for a in args), flush=True)
        sys.argv = ["build.py"] + args
        with no_pause():
            build.main(lambda: check_room(args))
        print("\nThe folder %s isn't needed to play: delete it if you want the room (about %d MB). Kept, it makes the next run of this same version "
              "short." % (args[args.index("--work") + 1], NEED_MB["--work"] // 2))
    except SystemExit as e:
        code = e.code if isinstance(e.code, int) else 0 if e.code is None else 1
        if code:
            print("\n%s" % e.code)
    except KeyboardInterrupt:
        code = 1
        print("\nStopped.%s" % ("" if half(args) else " Nothing was put into the game."))
    except OSError as e:
        code = 1
        said = build.why(str(e))
        print("\nThe setup stopped: %s" % (said if said != str(e) else "%s: %s\nClose the game, its launcher and your mod manager, then run this again." % (
            e.strerror or e, e.filename or "")))
    except Exception:  # noqa: BLE001  (shown, and the window kept open)
        import traceback
        traceback.print_exc()
        print("\nThis is a fault in the setup: please report it with the lines above.")
        code = 1
    if code and half(args):
        print(half(args))
    if asked:
        ask("\n%s. Press Enter to close." % ("Done. Turn on NVWorkshop.esp in the launcher's data files or your mod manager" if code == 0 else "It stopped (above)"))
    return code


if __name__ == "__main__":
    pool_worker()
    sys.exit(main() or 0)
