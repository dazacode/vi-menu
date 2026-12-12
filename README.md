# VI Menu

A mod menu for GTA VI (Xbox Series build 1.0.2.1, on a PC port), packaged as a
[Keystone](https://github.com/dazacode/keystone) mod for ScriptHook VI.

**F4** opens it. Arrow keys move, left/right change a value, Enter selects, Backspace goes back.

## What's in it

About 190 features: player (god mode, vitals, wanted level, invisibility, no ragdoll, no-clip),
weapons (give, ammo, infinite ammo), vehicles (spawn, repair, indestructible, boost), spawning
(peds, vehicles, objects, story characters), teleport (saved slots, coordinates), time and game
speed, weather, world (traffic and pedestrian density, police, explosions) and camera.
A feature only shows as usable when every game command it needs is in the installed native table
for the running build; experimental ones are locked until turned on in Settings.

## Install

1. ScriptHook VI 0.4+ as the Keystone mod `modpapi.scripthook-vi`, with its full native table
   (`extras/native_table_full.json` as `shvi/natives/1794606036.json`).
2. This folder as `mods/dazacode.vi-menu/` (`mod.json` + `vi_menu.asi`).
3. `keystone play`.

Optional, in ScriptHook VI's `shvi` folder: `vi-menu_models.txt` (spawner list, see `data/`),
`vi-menu_names.txt`, `vi-menu_autorun.txt`, and `vi-menu_cmd.txt`: commands run once and then
deleted (feature ids, `call NATIVE args`, `wait ms`), so a person or an AI agent can drive and
test the menu from outside the game; results go to `shvi.log`.

## Build

`set SHVI_SDK=<unpacked shvi-sdk-0.4.0>` then `build.cmd` (MSVC x64, CMake).

## Credits and license

Built on the trainer sample of [ScriptHook VI](https://github.com/modpapi/scripthook-vi) by modpapi:
`src/trainer/` is its engine, unchanged, and `src/main.cpp` its host glue with VI Menu's title,
colours and files. GPL-3.0-or-later, like ScriptHook VI. See `LICENSE`.

Not affiliated with Rockstar Games or Take-Two. Single player only. No game files.
