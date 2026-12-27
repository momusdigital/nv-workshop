#!/usr/bin/env python3
"""install.py BUILD DATA: a finished, checked build (firstrun/build.py) goes into a Data folder whole, or not at all.

  1. everything is copied to DATA\\NVWorkshop.new\\in, on the same drive, and its sizes compared with the build's list
     (stamp.py). Files in our folders that no setup built (a retexture, what the plugin noted down in play) are copied in beside it;
  2. the older version's files go to NVWorkshop.new\\out and the new ones take their place: ten renames, NVWorkshop.esp out first
     and in last, then build.txt, the list the plugin looks for;
  3. NVWorkshop.new is deleted.
An error before or in 2 puts everything back. If the PC stops in 2, NVWorkshop.new\\swap.txt is still there and the next run of the
setup puts the old files back before it does anything else (recover); what was put into our folders in between stays. A file marked read-only is deleted all the same, and one that
another program holds (an antivirus looks at each new file) is tried again for some seconds.

hold() keeps a second setup out of a folder this one works in."""
import filecmp
import os
import shutil
import stat
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import stamp  # noqa: E402

NEW = "NVWorkshop.new"
PARTS = [stamp.ESP] + stamp.OWN[::-1]  # out in this order, in in the other
LOCK = "NVWorkshop.lock"
WAIT = 10.0  # seconds a held file is tried again
there = os.path.lexists  # (a link that leads nowhere is there too)


def again(f, *a):
    end = time.monotonic() + WAIT
    while True:
        try:
            return f(*a)
        except PermissionError:
            if time.monotonic() >= end:
                raise
            time.sleep(0.25)


def move(a, b):
    b.parent.mkdir(parents=True, exist_ok=True)
    again(os.rename, a, b)


def wipe(d):
    """a folder deleted, read-only files in it too (Windows refuses those; elsewhere it is their folder that must be writable), or a file;
    of a link only the link, never what it leads to"""
    if d.is_symlink() or d.is_junction() or not d.is_dir():
        if d.is_file() and not d.is_symlink():
            os.chmod(d, os.stat(d).st_mode | stat.S_IWRITE)
        return again(d.unlink)

    def writable(f, path, error):
        if f not in (os.unlink, os.rmdir):
            raise error
        for p in (Path(path).parent, Path(path)):
            os.chmod(p, os.stat(p).st_mode | stat.S_IWRITE)
        again(f, path)
    shutil.rmtree(d, onexc=writable)


def hold(folder):
    """FOLDER for this setup alone until release(), or until it ends in any other way: a lock on an open file, which the PC takes back
    from a program that is gone, so an old lock file stops nobody. Returns the open file."""
    f = open(folder / LOCK, "a+b")
    try:
        if sys.platform == "win32":
            import msvcrt
            f.seek(4096)  # (a locked byte can't be read, and the number before it should be)
            msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        f.seek(0)
        who = f.read(20).decode("ascii", "replace").strip()
        f.close()
        raise SystemExit("NV Workshop's setup is already running%s and works in %s.\nLet it finish, or close its window, then run "
                         "this again." % (" (process %s)" % who if who else "", folder)) from None
    if sys.platform != "win32" and not ((folder / LOCK).exists() and os.path.samestat(os.stat(folder / LOCK), os.fstat(f.fileno()))):
        f.close()  # (deleted by the one that just ended, between our opening and our locking it)
        return hold(folder)
    f.seek(0)
    f.truncate()
    f.write(b"%d\n" % os.getpid())
    f.flush()
    return f


def release(f):
    if sys.platform == "win32":  # (it can't delete an open file)
        f.close()
    try:
        Path(f.name).unlink(missing_ok=True)
    except OSError:  # (Windows, while a scanner or a second setup looks at it: an old lock file stops nobody)
        pass
    f.close()


def keep(data, p, ours):
    """files put into part P of Data since the swap stopped, that no setup built: to the older ones, which come back. How many"""
    out, kept = data / NEW / "out", 0
    for f in sorted((data / p).rglob("*")):
        rel = f.relative_to(data)
        if f.is_file() and rel.as_posix().lower() not in ours and not ((out / rel).is_file() and filecmp.cmp(f, out / rel)):
            (out / rel).parent.mkdir(parents=True, exist_ok=True)
            if (out / rel).exists():
                wipe(out / rel)  # (it may be read-only)
            again(shutil.copy2, f, out / rel)
            kept += 1
    return kept


def back(data):
    """undoes what was done of the swap; stopped, it can be run again"""
    n, kept = data / NEW, 0
    ours = {f.lower() for f in [*stamp.read(n / "build.txt"), stamp.STAMP]}
    for p in reversed(PARTS):
        if there(data / p) and (there(n / "out" / p) or not there(n / "in" / p)):
            kept += keep(data, p, ours)
            if there(n / "in" / p):  # (made again by hand or a mod manager: neither the old one nor ours)
                wipe(data / p)
        if not there(n / "in" / p) and there(data / p):
            move(data / p, n / "in" / p)
        if there(n / "out" / p):
            move(n / "out" / p, data / p)
    for d in reversed((n / "swap.txt").read_text(encoding="utf-8").splitlines()):  # folders that weren't there before
        if (data / d).is_dir() and not any((data / d).iterdir()):
            (data / d).rmdir()
    if kept:
        print("Put into the mod's folders since then, and kept: %d files." % kept, flush=True)
    again((n / "swap.txt").unlink)  # first of all of NEW: with half of "in" deleted, the next run would take the old files for new ones


def recover(data):
    """a swap the PC stopped in: undone, or, when it was over, tidied up"""
    n = data / NEW
    if (n / "swap.txt").exists() and (n / "build.txt").exists():
        print("An earlier run stopped while it put its files in: putting the old ones back.", flush=True)
        back(data)
    if n.exists():
        try:
            wipe(n)
        except OSError as e:
            raise SystemExit("%s is left over from an earlier run and can't be deleted (%s: %s).\nClose the game, its launcher, your mod manager "
                             "and any window open on it, or delete that folder yourself, then run this again." % (n, e.strerror or e, e.filename)) from e


def tidy(n):
    """NEW away if it can be: what stays (Ctrl+C here too), the next run deletes"""
    try:
        wipe(n)
    except (OSError, KeyboardInterrupt):
        pass


def install(build, data):
    recover(data)
    want, had = stamp.read(build / stamp.STAMP), stamp.read(data / stamp.STAMP)
    if not want:
        raise SystemExit("no finished build in %s" % build)
    ours = {n.lower() for n in [*want, *had]}
    mine = [p.relative_to(data) for d in stamp.OWN for p in sorted((data / d).rglob("*")) if p.is_file()]
    mine = [p for p in mine if p.as_posix().lower() not in ours and p.as_posix().lower() != stamp.STAMP.lower()]
    n = data / NEW
    try:
        for rel in want:
            (n / "in" / rel).parent.mkdir(parents=True, exist_ok=True)
            again(shutil.copyfile, build / rel, n / "in" / rel)
        bad = stamp.differs(n / "in", want)
        if bad:
            raise OSError("%d files weren't copied whole (%s)" % (len(bad), bad[0]))
        for rel in mine:
            (n / "in" / rel).parent.mkdir(parents=True, exist_ok=True)
            again(shutil.copy2, data / rel, n / "in" / rel)
        for p in stamp.OWN:  # (back() takes a part that isn't in "in" for one already put in)
            (n / "in" / p).mkdir(parents=True, exist_ok=True)
        again(shutil.copyfile, build / stamp.STAMP, n / "build.txt")
        gone = [d for p in PARTS for d in reversed(Path(p).parents) if d != Path(".") and not (data / d).exists()]
        again((n / "swap").write_text, "".join("%s\n" % d.as_posix() for d in dict.fromkeys(gone)), "utf-8")
        again(os.rename, n / "swap", n / "swap.txt")  # (whole, or not there)
    except BaseException as e:
        tidy(n)
        if isinstance(e, OSError):
            raise SystemExit("The new files couldn't be copied to %s (%s: %s).\nNothing there has changed. Make room on that disk, and close the "
                             "game, its launcher and your mod manager, then run this again: what was built is kept, so it takes a minute." %
                             (data, e.strerror or e, e.filename or "")) from e
        raise
    try:
        for p in PARTS:
            if there(data / p):
                move(data / p, n / "out" / p)
        for p in reversed(PARTS):
            if (n / "in" / p).exists():
                move(n / "in" / p, data / p)
        again(os.rename, n / "build.txt", data / stamp.STAMP)
    except BaseException as e:
        if (n / "build.txt").exists():  # else that last rename is done: all of it is in, and a Ctrl+C now stops nothing
            back(data)
            tidy(n)
            if isinstance(e, OSError):
                raise SystemExit("The new files couldn't take their place (%s: %s).\nClose the game, its launcher, your mod manager and "
                                 "any window open on the Data folder, then run this again: what was built is kept, so it takes a "
                                 "minute." % (e.strerror or e, e.filename)) from e
            raise
    tidy(n)
    print("installed: %d files in %s%s" % (len(want), data, "; %d files there that no setup built are kept (%s)" % (
        len(mine), ", ".join(p.as_posix() for p in mine[:3])) if mine else ""), flush=True)


if __name__ == "__main__":
    lock = hold(Path(sys.argv[2]))
    try:
        install(Path(sys.argv[1]), Path(sys.argv[2]))
    finally:
        release(lock)
