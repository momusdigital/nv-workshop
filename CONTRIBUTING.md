# Contributing to NV Workshop

This is an early beta, so a report from a real game is worth as much as a fix. Criticism of how it plays is welcome too.

## Reporting a problem

Open an issue with what happened, what you expected, and:

- **for the setup program:** `%LOCALAPPDATA%\NVWorkshop\work\setup.log`, your Windows version, and where the games are from (Steam, GOG, Epic, another
  language). If it worked on your Windows PC, please say so as well: we have never seen it run there;
- **for the game:** `NVWorkshop.log` from New Vegas's own folder, the settlement, what you did just before, and your xNVSE plugins;
- **for a crash:** also `nvac.log` or your crash logger's log.

Look through a log before you post it: it can hold folder names, and with them your Windows user name.

## What would help most

1. Runs of the setup program on Windows, above all with Mod Organizer 2, a virus scanner, games on two drives, or games in another language.
2. A settlement built by hand from an empty place, over several game days.
3. The parts no person has tried: the list is at the top of [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

## Changing the code

- `plugin/build.sh` builds the plugin (mingw-w64 i686).
- Engine calls are by address for FalloutNV.exe 1.4.0.525. Say in a comment what each new address is, and check the bytes before you patch anything, as
  the existing hooks do.
- Where the behaviour is Fallout 4's, say which function or script it comes from. Where it isn't exactly Fallout 4's, mark it `APPROX(name)` or `OURS(name)`.
- Never add files taken from either game, or tables made from them.
- Keep changes small, and say in the pull request how you checked them in the game.

## AI-written contributions

This project was written by AI agents, so AI help is fine. Say so in the pull request, and test the change in the game yourself.

## Licence

By contributing you agree that your work is released under the MIT licence, like the rest of the project.
