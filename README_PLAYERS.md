# NV Workshop 0.1.0 (early beta)

Fallout 4's settlement building in Fallout: New Vegas. Build at 12 places in the Mojave: shacks, furniture, generators and
wires, crops, water, stores and laser turrets. Settlers move in, work, trade, and get raided.

**This is not a finished mod.** It is a 0.x release, and by installing it you are one of its first testers. Sorry about that: we
are too few to play all of it ourselves.

- **The setup program has finished on one real Windows PC so far**, and we haven't started the game with this mod on Windows. The setup is
  still the part most likely to fail.
- **Large parts have only been tested by scripts**, never by a person playing: settlers' jobs, shops, supply lines, raids while you are away.
- **Known faults are in it.** KNOWN ISSUES lists them, and what nobody has tried yet.
- **Don't use it on a save you care about.** Make a save before you install it, and keep it.

Tell us what breaks, what feels wrong and what you would do differently; harsh is fine. "Reporting a problem" below says what to send.

## What you need

- Fallout: New Vegas 1.4.0.525
- xNVSE 6.4 or later (https://github.com/xNVSE/NVSE/releases), and JIP LN NVSE (https://www.nexusmods.com/newvegas/mods/58277)
- Your own copy of Fallout 4 on the same computer. Tried with the version Steam gives you today (December 2026) and with the old
  1.10.163: both convert all pieces, so there is no need to downgrade. The pieces are converted from your files; nothing from either game
  is in this download. No New Vegas or Fallout 4 DLC is needed.
- About 2.5 GB of free space
- Recommended: New Vegas Anti Crash

## If the setup can't use your Fallout 4

Any version should do. If the setup stops on one of Fallout 4's files, let Steam verify Fallout 4's files first and run it again. If it
still stops, please tell us, and use the files of version 1.10.163 (from before the April 2024 update), which we made this with. On Steam
you can download them beside your game: your installed Fallout 4 stays as it is. You need about 27 GB free until the setup is done.

1. Press Windows + R, type `steam://open/console` and press Enter. Steam opens with a Console tab.
2. Paste these one at a time, and wait until the console says that the download is complete before the next:

       download_depot 377160 377161 7497069378349273908
       download_depot 377160 377163 5819088023757897745
       download_depot 377160 377164 2178106366609958945

   (5, 18 and 3 GB. The console says "Depot download complete" and the folder when each one is done.)
3. Make a folder, like `D:\Fallout 4 old`. Steam put the downloads into `steamapps\content\app_377160` in its own folder, usually
   `C:\Program Files (x86)\Steam`. Move what is inside the three `depot_...` folders there into yours, **in this order**: `depot_377161`,
   `depot_377163`, `depot_377164`. The `Data` folders become one. When Windows says that `Fallout4 - Meshes.ba2` is already there, choose
   Replace: the second one is the right one. `D:\Fallout 4 old\Data\Fallout4.esm` must be there at the end.
4. The setup would pick your installed Fallout 4 by itself, so tell it about the old one. Open the folder with `NVWorkshopSetup.exe`, click
   into the address bar, type `cmd`, press Enter, and run:

       NVWorkshopSetup.exe --f4-data "D:\Fallout 4 old\Data"

   Started like this it asks nothing and builds into New Vegas's `Data` folder. With Mod Organizer 2, add your mod's folder at the end
   of that line: `--out "D:\MO2\mods\NV Workshop pieces"`.
5. When it says done, you can delete `D:\Fallout 4 old` and the `app_377160` folder.

A "downgrader" that only swaps `Fallout4.exe` isn't enough: the setup reads the `.ba2` archives and `Fallout4.esm`, not the program.
The steps are for Steam. We have not tried Fallout 4 from GOG, Epic or the Microsoft Store: please tell us how it went.

## Install

1. Copy the zip's `NVSE` folder into New Vegas's `Data` folder, the whole folder: the plugin is then
   `Data\NVSE\Plugins\NVWorkshop.dll`.
2. Unpack `NVWorkshopSetup.exe` from the zip's `NV Workshop` folder to any place and run it once. It finds both games and
   builds the pieces into New Vegas's `Data` folder. Leave its window open until it says Done: this takes half an hour to
   an hour. If it can't find a game, it asks for the game's folder. If it stops, it says why and what to do.
3. Turn on `NVWorkshop.esp` in the launcher's data files or your mod manager.

Windows may say that it doesn't know the program ("Windows protected your PC"): choose More info, then Run anyway. If a virus
scanner takes the program away, allow it in the scanner, then unpack it again.

The setup leaves its work folder, about 600 MB, at `%LOCALAPPDATA%\NVWorkshop\work` (paste that into Explorer's address bar). The
game doesn't need it: delete it if you want the room.

### Mod managers

Mod Organizer 2:

1. Install the zip as a mod and turn it on.
2. Add `NVWorkshopSetup.exe` to Mod Organizer's list of programs. It is in that mod's own folder, under `NV Workshop`. Run it from
   Mod Organizer, so that it sees your profile's plugins.
3. When it asks where the pieces go, type a new folder inside Mod Organizer's `mods` folder, with its whole path, like
   `D:\MO2\mods\NV Workshop pieces`.
4. When it says Done, press Refresh (F5) in Mod Organizer. Turn on the new mod and `NVWorkshop.esp`.

Vortex: install the zip. `NVWorkshopSetup.exe` is then in `Data\NV Workshop`. Run it and press Enter: Vortex leaves the files it
puts into `Data` alone. To have them as a mod of their own, type an empty folder instead, zip what is in it and install the zip.

For an update, run the new version's setup and give the same place again: the old pieces are replaced. Files of your own in the
mod's folders stay, unless they have the name of one of ours: put a retexture into a mod of its own, not over our files.

The same without questions: `NVWorkshopSetup.exe --out "D:\MO2\mods\NV Workshop pieces" --plugins "...\profiles\Default\plugins.txt"`
(plugins that aren't in New Vegas's own `Data` folder don't count then).

## Play

Find the workbench with the blue clamps at one of the 12 places below. Wolfhorn Ranch is yours as soon as you use its
bench; at the others, whoever is hostile has to be cleared out first.

| | |
|---|---|
| E at the bench, or hold the view key (F) 1.5 seconds | the build menu, anywhere in a settlement of yours with the view key |
| R at the bench | what is stored in it |
| arrow keys, or Shift + WASD | choose a category and a piece |
| E, hold E, Tab | build it, adjust it with the mouse, put it back |
| Q / C, mouse wheel | rotate, push away or pull closer |
| Tab from the menu | walk around in build mode: E brings the menu back, Tab leaves |
| aiming at a piece | G move, Z store, X scrap, R repair, T wire |
| T on one piece, then on another | a wire between them; on two that are wired, it takes the wire off |
| X, aiming at a wire | take it off |
| T in the build menu | store all the junk you carry |
| E on a settler, then on a bed, crop, store or post | give them that job |
| aiming at a settler | X send to another settlement, Q set up a supply line |
| talking to a settler | trade things with them, ask what the settlement needs |
| F7 | your settlements: people, food, water, beds, defense, happiness; Enter for one's details |

Scrapping what lies around gives the materials. What you store goes into the workbench. Building, repairs and the crafting
stations use what is in the workbench, and in those joined to it by supply lines.

When a piece can't go where you hold it, it turns red and the menu says why. Doors go into a doorway only: hold one near the
opening and it snaps in. Crops need soil under them, and what hangs on a wall needs a wall behind it.

Shops trade from 7:00 to 20:00, bars until midnight, and their income goes into the settlement's workbench. Dismiss a companion
and you can send them to live in one of your settlements.

With the NV Destruction mod, walls and furniture break; aim at one in build mode and press R to repair it. In versions newer
than 2.1.0 they lose single boards and metal sheets. A wall with nothing left standing leaves a see-through copy of itself that
build mode shows: aim at it and press R to build it again, or X to clear it away. A repair or a rebuild costs a tenth of what the piece
cost; clearing gives nothing back. A turret whose floor is blown out goes with it: rebuild the floor first, then the turret.

Short of a material for the piece in your hand? T tags it: junk lying about that holds it then says so after its name, until you
press T again.

A big settlement (10 to 40 people, those on its supply lines counted) with a store of the largest kind draws a merchant with
special goods, one for each kind of store. Give them that store to work at.

Ten short lessons appear the first time each thing comes up, as in Fallout 4. To turn them off, put `[Tips]` and below it
`bShow=0` into `Data\NVSE\Plugins\NVWorkshop.ini` (make the file if it isn't there). A piece clicks when it snaps to
another; `[Build]` and `bSnapSound=0` in the same file turn that off.

The places: Wolfhorn Ranch, California Sunset Drive-in, Mountain Shadows Campground, Raided Farmstead, Horowitz Farmstead,
Poseidon Gas Station, Mole Rat Ranch, Junction 15 Railway Station, Mojave Drive-in, Emergency Service Railyard,
Spring Mt. Ranch State Park, East Pump Station.

## Reporting a problem

On the mod's Nexus page (Bugs or Posts) or at github.com/momusdigital/nv-workshop (Issues). It helps most to have:

- **The setup stopped or went wrong:** `%LOCALAPPDATA%\NVWorkshop\work\setup.log`, your Windows version, and where you have the games
  from (Steam, GOG, Epic, another language).
- **Something in the game:** `NVWorkshop.log` from New Vegas's own folder (`NVWorkshop.prev.log` too, if you started the game again since), the settlement,
  what you did just before, and your list of xNVSE plugins.
- **A crash:** also `nvac.log`, or the log of your crash logger.

Look through a log before you post it: it can hold the names of your folders, and with them your Windows user name.

It worked? That is worth telling us too, above all on Windows.

## Uninstall

Load a save from before the mod if you can. A later save loads too, with everything you built gone. Then delete, or turn off in your
mod manager what you installed with it:

- in New Vegas's `Data` folder: `NVWorkshop.esp`, `NVWorkshop`, `meshes\nvws`, `textures\nvws`, `Sound\Voice\NVWorkshop.esp` (a
  folder), `Menus\nvws`, `NVSE\Plugins\NVWorkshop.dll` and, if you made it, `NVSE\Plugins\NVWorkshop.ini`
- `NV Workshop` there, if a mod manager or you put the whole zip into `Data`
- `NVWorkshop.new` and `NVWorkshop.lock` there, if a setup was ever stopped halfway. Files of your own can be in `NVWorkshop.new`: run the
  setup once more before you delete anything, and it puts them back
- `%LOCALAPPDATA%\NVWorkshop`, the setup's work folder
- in New Vegas's own folder: `NVWorkshop.log` and `NVWorkshop.prev.log`
- with Mod Organizer 2: `NVWorkshop` and `Menus\nvws` in its Overwrite folder, where the game's own writing goes
- beside each save, the files of its name that end in `.nvws` and `.nvws.bak` (from a version before 25 December also `.nvws` and a
  word, `.nvsettle`, `.settlers`, `.supply` and `.trade`)

Known issues and saves: see KNOWN ISSUES.
