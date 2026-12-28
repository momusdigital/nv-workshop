# How NV Workshop 0.1.0 was tested, and what wasn't

Short version: scripts have tested nearly all of it in the real game on Linux. A person has tried some of it. On Windows only the setup program has run, on one PC.

## What was tested, and how

- **Checks without a game** (seconds): the plugin's settlement, power, trade and save arithmetic against known answers from Fallout 4's code, and the
  tables, the plugin file and the meshes the setup program writes.
- **97 groups of tests in the real game** (3,104 checks): a script starts New Vegas with the mod, does things (places pieces, wires, saves and loads,
  starts raids, passes days) and reads the game's own state for the result: positions, records, inventories, who is in combat. Most of the build menu's tests press
  real keys. They ran on nine copies of the game under Proton on Linux. Every group passed. A few only did on a
  second run, and we looked at each of those: it was the test itself (a piece put on ground too steep for it, a key press lost while nine games ran at once), but for one
  real fault, a settler's answer that sometimes doesn't open when the game stalls. It is in the known issues.
- **The plugin as it ships.** Those tests need a build with test commands in it. The player build was started on its own, with and without New Vegas Anti Crash,
  and built, wired, saved and loaded through real keys.
- **The setup program as it ships**, run whole from an empty folder under Wine on Linux. It took 27 minutes, wrote 4,084 files (380 MB) and stopped with no error. What it built was compared file by file with the build the tests ran on:
  the same but for the version, the order of some records, and three see-through copies made of one part instead of two.
- **The setup program on Windows** (27 and 28 December 2026): the zip from GitHub on one Windows 11 PC, with game files copied there, not installed from a store.
  With Fallout 4 1.10.163 it wrote the same 4,084 files as on Linux, but for the order of some collision points in six meshes and three small text files. With the version Steam gives you today,
  whose archives have a newer format, it converted all 571 pieces and skipped none. About 22 minutes each. One more run stopped at the last check and installed nothing, as it should:
  that PC's New Vegas had lost 418 of its own meshes.
- **By hand:** a few hours of play on Linux, in settlements a script had built: building, scrapping, repairing, and raids by raiders and super mutants. That play found
  faults that no script had, which is why we ask for yours.

## What wasn't

- **The game with this mod on Windows.** Mod Organizer 2, Vortex and games installed from a store haven't been tried there with the setup program either.
- **A settlement from nothing to a working town, by hand.**
- Everything under "Nobody has tried this yet" in [KNOWN_ISSUES.md](KNOWN_ISSUES.md).
- Tale of Two Wastelands, other languages than English, and most other big mods.
- Pieces made from today's Fallout 4, in the game: every test above played with pieces from version 1.10.163. We compared some textures and icons from both, and the differences are too small to see.
- Fallout 4 from GOG, Epic or the Microsoft Store.

The test scripts need a harness that isn't public yet, so they aren't in this repository.
