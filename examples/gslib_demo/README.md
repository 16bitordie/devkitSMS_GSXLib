# gslib_demo

The original **GSLib_Demo** by Psidum, taken from the `c/example` folder of [his GSLib repository](https://github.com/sverx/GSLib) and adapted to build inside the devkitSMS tree.

It's a small Zelda-style playable demo (with Golden Axe Warrior graphics) showing how the [GSLib](../../GSLib/README.md) scroll engine integrates in a real game structure:

* 8-way scrolling with the player kept centered except near the map edges
* per-metatile collision detection (`GSL_metatileLookup` + a lookup table in `resources.c`)
* a scrolltable copied to RAM and modified at runtime: cut down trees and cactii with the attack button (`GSL_metatileUpdate`), and activate tombstones to remove fences / extend bridges (`GSL_metatileUpdateCustom`)
* data-driven destruction: which metatiles are destructible and what they turn into is described by `metatilesDestructionLUT` in `resources.c` (one table lookup, no per-metatile code)
* data-driven triggers: side effects that reach beyond the attacked cell (removing fences, extending bridges) are declared in the `triggers` table of `resources.c` as lists of (column, row, new metatile) effects, applied generically by `applyTrigger()`
* animated player sprite via SMSlib (`SMS_addSprite` + `UNSAFE_SMS_copySpritestoSAT` + tile streaming each frame)
* background music through PSGlib (`PSGPlay` / `PSGFrame`)

Controls: D-Pad to move, button 2 to attack. Walk onto the dungeon entrance to "complete" the demo (it restarts).

## Folder contents

* `main.c` - game logic (only the `#include` lines were adapted from the original)
* `resources.c` - sprite animation tables, the metatile collision LUT and the metatile destruction LUT
* `assets/` - binary assets (tiles, palettes, scrolltable, metatiles, `village.psg` music), generated with the **UGT** tool from the original GSLib repository
* `graphic/` - the source graphics, including the [Tiled](https://www.mapeditor.org/) document the map was drawn with

## Building

```
make
```

(on Windows without GNU make you can use `mingw32-make`; the assets are converted at build time with `assets2banks.py`, so a Python interpreter is required - use `make PYTHON=python3` if your interpreter is named that way)

This produces `gslib_demo.sms`, which you can run on any Master System emulator (Emulicious, MEKA, Mednafen...) or real hardware.
