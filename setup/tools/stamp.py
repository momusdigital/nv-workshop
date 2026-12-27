#!/usr/bin/env python3
"""stamp.py DATA [--check]: NVWorkshop\\build.txt, what the setup built: its version, the data's version, and every file of the
mod with its size. The plugin reads it at the main menu (plugin/ws_stamp.inc) and says so when it is missing, when files are, or
when another version made it; the setup reads it to know which files of an older version are ours to replace. The setup writes it
last (firstrun/build.py); by hand for a folder built before 25 Dec. --check compares and changes nothing (exit 1: not whole)."""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
OWN = ["meshes/nvws", "textures/nvws", "Sound/Voice/NVWorkshop.esp", "NVWorkshop"]  # the folders that are the mod's
ESP, STAMP = "NVWorkshop.esp", "NVWorkshop/build.txt"
# in them but not of the build: what the plugin writes in play, lab_sync.sh's line, the stamp itself
KEEP = re.compile(r"nvworkshop/(pipoff_saves\.txt|[^/]*\.xml|lab\.txt|build\.txt)$")


def versions():
    """(the setup's version, the data's): the plugin's own two numbers (pack.sh puts them in version.txt)"""
    v = HERE.parent / "version.txt"
    if v.exists():
        a, b = v.read_text().split()
        return a, int(b)
    p = HERE.parent / "plugin"
    return (re.search(r'kVersionText = "([0-9.]+)"', (p / "nvworkshop.cpp").read_text(encoding="utf-8"))[1],
            int(re.search(r"kDataVersion = (\d+)", (p / "ws_stamp.inc").read_text(encoding="utf-8"))[1]))


def files(data):
    """{path below DATA, with /: size} of the mod's files there"""
    got = {p.relative_to(data).as_posix(): p.stat().st_size for d in OWN for p in (data / d).rglob("*") if p.is_file()}
    if (data / ESP).is_file():
        got[ESP] = (data / ESP).stat().st_size
    return {n: s for n, s in sorted(got.items()) if not KEEP.match(n.lower())}


def text(data):
    got = files(data)
    return "NV Workshop build\nsetup %s\ndata %d\nfiles %d\n" % (*versions(), len(got)) + \
        "".join("%d %s\n" % (s, n.replace("/", "\\")) for n, s in got.items()) + "end\n"


def read(path):
    """{path: size} of a build.txt; {} without one, or for one cut short"""
    try:
        lines = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
    except OSError:
        return {}
    if not lines or lines[-1] != "end":
        return {}
    return {n.replace("\\", "/"): int(s) for s, n in (l.split(" ", 1) for l in lines[4:-1])}


def differs(data, want):
    """what of WANT is missing or has another size in DATA"""
    got = {n.lower(): s for n, s in files(data).items()}
    return [n for n, s in want.items() if got.get(n.lower()) != s]


if __name__ == "__main__":
    D = Path(sys.argv[1])
    if "--check" in sys.argv:
        want = read(D / STAMP)
        bad = differs(D, want)
        print("%s: %d files%s" % (STAMP, len(want), ", %d not as built: %s" % (len(bad), ", ".join(bad[:5])) if bad else "") if want else "no " + STAMP)
        sys.exit(1 if bad or not want else 0)
    (D / STAMP).write_text(text(D), encoding="utf-8")
    print("%s: %d files" % (STAMP, len(files(D))))
