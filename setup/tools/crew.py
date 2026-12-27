#!/usr/bin/env python3
"""crew.py: the worker processes of the setup's steps. multiprocessing's Pool puts a new worker where one ended (a virus scanner, or
Windows when the memory is full) and waits for ever for the work the old one had; it also waits for ever when its own thread that reads the
results fails. This one ends the step at once, and build.py's why() tells the player."""
import multiprocessing.pool
import os
import sys
import threading
from multiprocessing.connection import wait

FORK = "spawn" if sys.platform == "win32" else "fork"
KILLED = "a process of the setup was ended from outside"
ITSELF = "a worker process ended itself:"  # (why follows, on this line; one that is killed can't say this)
OWN = 3  # what a step ends with when it said why itself (nvws_setup.py's run_tool too)


def jobs(n):
    """how many workers: --jobs on the command line, else N"""
    return int(sys.argv[sys.argv.index("--jobs") + 1]) if "--jobs" in sys.argv else n


def work(*args):
    """a worker process"""
    try:
        multiprocessing.pool.worker(*args)
    except BaseException as e:
        said = e.code if isinstance(e, SystemExit) and isinstance(e.code, str) else "a fault in the setup (%s: %s)" % (type(e).__name__, e)
        print("%s %s\n" % (ITSELF, " ".join(said.split())), end="", file=sys.stderr, flush=True)
        raise


class Pool(multiprocessing.pool.Pool):
    @staticmethod
    def Process(ctx, target, **kw):
        return ctx.Process(target=work, **kw)


def pool(jobs, init=None, args=(), how=None):
    p = Pool(jobs, init, args, context=multiprocessing.get_context(how))
    threading.Thread(target=watch, args=(p, list(p._pool)), daemon=True).start()
    return p


def watch(p, crew):
    ended = []
    while p._state == multiprocessing.pool.RUN and not ended and p._result_handler.is_alive():
        ended = wait([w.sentinel for w in crew], 1)  # none ends by itself while the pool runs
    if p._state != multiprocessing.pool.RUN:
        return
    try:
        if ended:  # (the thread's own error is on the screen already)
            print(KILLED, file=sys.stderr, flush=True)
        for w in crew:
            w.kill()
    finally:
        os._exit(OWN)
