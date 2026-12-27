# Known issues in 0.1.0 (early beta)

**What you need:** Fallout: New Vegas 1.4.0.525, xNVSE, JIP LN NVSE, and your own Fallout 4 (its settlement pieces are
converted from your copy by the setup program). New Vegas Anti Crash is strongly recommended.

## Nobody has tried this yet

Scripts have run all of it in the real game, many times. No person has, so expect rough edges, and please tell us what you find:

- **The setup program on Windows.** Every run so far was on Linux, under Wine.
- **Today's Fallout 4.** We converted from version 1.10.163, from before the 2024 update. The setup program is written to read the newer files too, but we
  have none to try it on.
- The game itself on Windows with this mod: we play on Linux, under Proton.
- A settlement from an empty place to a working one, by hand, over many days. Our own play was in bases that a script had built.
- Giving settlers jobs and beds, sending them to another settlement, and new settlers coming by the radio beacon.
- Buying from the shops, supply lines, special merchants, and companions who live in a settlement.
- Raids while you are away.
- Switches with levers, timers, pressure plates, tripwires, traps, bells and sirens.
- Picking crops, drinking at pumps, cooking, sleeping, radios and display racks, as a settlement's pieces offer them.
- Other big mods next to it. We play with New Vegas RTX, texture packs, NV Destruction and the usual xNVSE plugins. Tale of Two Wastelands is not tested.

## Faults we know of

- **Some settlers run about in their underwear.** Seen at one settlement; the cause isn't known.
- **An attacker can get stuck** inside a cliff. The raid then goes on until the attackers give up, after up to half an hour.
- **Some trees, tires and agave can't be scrapped**, most of them at Junction 15 Railway Station.
- **A gate that sank into the ground** in a base built with a test version before this one stays there. Scrap it and build it again.
- **During and after a raid** the corner messages can lag: a line like "1 attacker left" may show a minute after the raid is over.
- **On the settlements page (F7)** a long line runs on over the settlement below it.
- **When the game runs slowly, a settler's answer may not open** ("Need anything?", for one): New Vegas drops a box that is asked for while the last one
  still closes. Press E and ask again.
- Now and then the game doesn't write a save that was asked for in the console. Look at the list of saves, or save from the menu.

## Not in this version

- Keyboard and mouse only: the build menu has no gamepad controls.
- The power armor station is for looks only, and the build menu says so.
- Some devices are simpler than Fallout 4's: a television shows a still picture, the loudspeaker plays one tone at 25
  pitches, a pressure plate feels people, bodies and dropped weapons but nothing else dropped on it, and the armor bench
  opens New Vegas's crafting menu.
- The only turrets are the Laser Turret and the Heavy Laser Turret. New Vegas has no others that stand on their own.
- A turret can't hit an enemy standing right at its base: New Vegas's sentry gun doesn't aim that low. Put two where they
  cover each other.
- A piece that snaps to another can pass through the rocks of New Vegas's hills, so that a fence can follow a slope. Where
  one of New Vegas's own walls or things is in the way it doesn't snap, and overlaps between your own pieces are refused.
- Most machines stand still (a fan and a mirror ball turn, a switch's lever moves; a running generator makes its sound).
- A new wire is refused when a wall is in its way. One that is up already can end up in a wall when you move what it hangs on.
- Crops need soil under them, as in Fallout 4: sand, dirt and grass will do, rock, roads and floors won't.
- Fallout 4's two big water purifiers may stand on dry ground here: New Vegas's settlements have next to no water.
- Settlers walk up stairs, over floors and through doors you build. They can't jump or climb: a floor no stair leads to stays
  empty, and a bed there isn't used.
- A gate's open leaf takes room: right against a house it leaves no way past. A settler shut in like that is let out after
  half a minute.
- The radios play Mojave Music Radio until Radio New Vegas is on the air in your game.
- Settlers have no spoken lines for being commanded. A supply line needs no perk.

## Saves

- Each save has one small file of the same name beside it, `.nvws`, with your settlements in it. Copy it together with the save.
  A save that is loaded without it keeps what you built, but who works where, the stores and what you scrapped start over; the
  game tells you before that can happen, so you can put the file back.
- A save made while the mod is off has lost all you built, and the settlers: the game drops what belongs to a mod that isn't there.
  Loading one with the mod back on tells you so. Go back to a save from before. If only its plugin was off (the game started without
  xNVSE), what you built is still there, and who works where and the shops are as the mod last saved them.
- To uninstall, load a save from before the mod if you can. A later save loads too, with everything you built gone. The files to
  delete: README, Uninstall.

## Settlers

- They can't be killed by anyone but you, as in Fallout 4: raiders and falls knock them down and they get up. One you
  kill stays dead, also when it was a stray round of yours in a raid.
- Settlers and turrets never fight you back, however often you hit them.
- Now and then someone stands still for up to half a minute on the way, most often after a fight, then walks on. One who gets no
  nearer to a bed for over a minute is set beside it.

## With the NV Destruction mod

- Boards and metal sheets break one by one only with a version newer than 2.1.0. With 2.1.0, walls lose chunks.
- Raiders' explosives can blow holes in your walls and towers. A turret blows up when its floor goes. Stairs, furniture and
  walls stay up in the air.
- A destroyed wall's rubble is gone after you load a save.
- Loading a save makes damaged walls whole again, without a repair.

## New Vegas's own problems, easier to meet while building

- **Free camera (`tfc`):** turn it off before fast travel, a long teleport or a load. With it on, the game cancels loading
  jobs that are still running, and a later load can crash.
- **Timescale:** keep the default, 30. At 1, a jump of many hours stalls the game and leaves people standing around.
- **Texture packs:** the pieces use New Vegas's texture paths, so packs apply to them, if archive invalidation is on (any
  mod manager does it).
- **Linux (Proton):** now and then the game hangs in the graphics layer a few seconds after a load. Start it again; the
  save is fine.
