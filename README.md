# NV Workshop 0.1.0 (early beta)

Fallout 4's settlement building in Fallout: New Vegas: claim one of 12 places in the Mojave, scrap what lies around, build with 531 of
Fallout 4's pieces, wire up power, and settlers move in, work, trade and get raided.

**This is a 0.x release and it isn't finished.**

- **The setup program has never run on a real Windows PC**, only on Linux under Wine.
- **Much of it has only been tested by scripts** that drive the real game. Nobody has yet played a settlement from an empty lot to a working town by hand.
- **There are faults we know of.** [KNOWN_ISSUES.md](KNOWN_ISSUES.md) has them, and the list of what no person has tried.

We are too few to test all of it ourselves, so if you install it you are a beta tester, and we're sorry about that. Criticism is welcome, in
[Issues](https://github.com/momusdigital/nv-workshop/issues) or on [Nexus Mods](https://www.nexusmods.com/newvegas/mods/101336). [CONTRIBUTING.md](CONTRIBUTING.md) says which logs help.

> **AI-made.** The plugin, the setup program, the tests and the documentation were written by AI coding agents (Claude by Anthropic), directed and
> play-tested by Momus Digital. [TESTING.md](TESTING.md) says how it was checked and what wasn't.

## Download

The zip is under [Releases](https://github.com/momusdigital/nv-workshop/releases) and on [Nexus Mods](https://www.nexusmods.com/newvegas/mods/101336). [README_PLAYERS.md](README_PLAYERS.md)
has the install steps, the keys and how to uninstall.

**You need your own Fallout 4.** Nothing from either game is in the download or in this repository: the setup program reads your copy of both games
and builds the pieces on your PC, in half an hour to an hour. The game also needs [xNVSE](https://github.com/xNVSE/NVSE/releases) and JIP LN NVSE.

## What is in here

| Folder | What it is |
|---|---|
| `plugin/` | the xNVSE plugin: the build menu, placing and snapping, power, settlers, stores, raids, saves. One C++ unit, `nvworkshop.cpp`, with its parts in `ws_*.inc` |
| `setup/` | the setup program: Python scripts that convert Fallout 4's pieces and write the plugin's tables. `setup/tools/firstrun/build.py` runs the steps |

Comments in the code give the game functions a part works with, by address: FalloutNV.exe 1.4.0.525 and Fallout4.exe 1.10.163. `APPROX(name)` marks a place that
isn't exactly Fallout 4's, and `OURS(name)` one that is our own choice. [APPROX.tsv](APPROX.tsv) says for each what a player would notice.

## Building from source

**The plugin** needs only the mingw-w64 cross-compiler (Linux: `apt install g++-mingw-w64-i686`; macOS: `brew install mingw-w64`):

    plugin/build.sh

That gives `plugin/NVWorkshop.dll`, for `Data\NVSE\Plugins`. Code under `NVWS_TESTBUS` adds commands for automated tests; it needs a test harness that
isn't in this repository.

**The setup program** runs from source with Python 3.12 and NumPy, Pillow, SciPy, PyFFI and nifgen (both from the
[Blender niftools add-on](https://github.com/niftools/blender_niftools_addon)). It also reads ten small tables of our own decisions, such as which Fallout 4 piece goes
into which menu and what New Vegas item a component becomes. They are lists of both games' record names, so they aren't in this repository; the
released `NVWorkshopSetup.exe` has them inside, under `nvws/rulings`.

    python setup/tools/firstrun/build.py --help

## Licence

MIT, see [LICENSE](LICENSE). Fallout 4 and Fallout: New Vegas belong to Bethesda Softworks; this project isn't connected to them.
