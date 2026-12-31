GSXLib
======

**GSXLib** (General Scroll eXtended Library) is a generalized version of Psidum's [GSLib](../GSLib/README.md) scroll engine for the SEGA Master System, supporting square metatiles of three sizes — selected at **compile time**, so there is zero runtime cost compared to the original library:

| Module | Metatile | Pixels | Notes |
|---|---|---|---|
| `GSXLib_MT2.rel` | 2×2 tiles | 16×16 | the code of GSLib 1.0 (verified instruction by instruction) but for the fixes below; data is byte-compatible |
| `GSXLib_MT4.rel` | 4×4 tiles | 32×32 | bigger maps in the same ROM/RAM budget |
| `GSXLib_MT8.rel` | 8×8 tiles | 64×64 | maximum map compression |

Larger metatiles actually make the scroll *cheaper* per frame (fewer metatile pointer resolutions per strip update), at the cost of less graphical variety per screen.

### How to use it

The API is **exactly the same `GSL_*` API as GSLib** (see [GSXLib.h](src/GSXLib.h) for the commented reference). To pick a metatile size:

* include `GSXLib.h` in your sources
* link the matching module, e.g. for 4×4:
```
  sdcc -o your_program.ihx -mz80 --no-std-crt0 --data-loc 0xC000 crt0_sms.rel your_program.rel GSXLib_MT4.rel SMSlib.lib
```
* provide the scrolltable and metatile definitions in the matching format — see **[FORMATS.md](FORMATS.md)** for the complete specification (header layout, packed IDs, per-size constraints), **[PROPERTIES.md](PROPERTIES.md)** for the recommended per-subcell properties export (16×16 gameplay granularity at any metatile size), and **[PARALLAX.md](PARALLAX.md)** for raster parallax strips over a GSXLib background

Switching size later means relinking against another module and regenerating the data: no game code changes.

### Sideways-only builds

For a map that only scrolls left and right - a stage one screen tall, say - link `GSXLib_MT2_H.rel`, `GSXLib_MT4_H.rel` or `GSXLib_MT8_H.rel` instead (GSXLib.c built with `GSL_HORIZONTAL_ONLY`). The window stays at y 0: `GSL_positionWindow` and `GSL_scroll` ignore y. A column is the screen's 24 rows instead of the name table's 28, no row ever comes in, and the vertical scroll's code is left out. A map one screen (192 px) tall works as it is, with no rows of padding; a taller one shows its top 192 px. The API and the data are the same, and so is the screen, frame by frame.

The [gsxlib_sideways](../examples/gsxlib_sideways/README.md) example runs both builds headless on the same pad and checks they show the same screen every frame; what it measures (cycles of each call):

| full → sideways-only | MT2 | MT4 | MT8 |
|---|---|---|---|
| `GSL_scroll` bringing a column in | 4,595 → 3,770 | 4,043 → 3,158 | 4,347 → 2,834 |
| `GSL_VBlank` writing a column | 2,970 → 2,291 | 2,966 → 2,291 | 2,966 → 2,291 |
| `GSL_scroll`, `GSL_VBlank` without one | 360, 433 → 315, 406 | 360, 433 → 315, 406 | 360, 433 → 315, 406 |
| `GSL_refreshVDP` | 206,687 → 177,267 | 174,107 → 149,195 | 160,915 → 137,987 |
| code | 2,274 → 1,439 bytes | 2,426 → 1,588 bytes | 2,921 → 2,079 bytes |
| RAM | 263 → 247 bytes | 319 → 303 bytes | 467 → 435 bytes |

### Fixes over GSLib 1.0

All three sizes have them; the API and the data stay the same.

* `GSL_VBlank` writes a row or column once. GSLib's rewrote the last one at every call until the next `GSL_scroll` (the status that asks for it was only cleared there), so a game that called `GSL_VBlank` on a frame without `GSL_scroll` paid for a whole column (28 rows) or row again.
* `GSL_positionWindow` sets the scroll registers with interrupts off, and leaves them on or off as it found them. In GSLib an interrupt between the two writes of a register (its handler reads the status port, which starts the pair over) left the control port out of step: the scroll wasn't set, and the writes after it (the `GSL_refreshVDP` that follows) went to the wrong place.
* `GSL_refreshVDP` always returns with interrupts enabled. GSLib's left them disabled when the window's x mod 256 was 248-255 (the second write of each row is empty there and the jump past it skipped the `ei`), and a `SMS_waitForVBlank` after it, with nothing turning them back on in between, waited forever.
* `GSL_VBlank` saves the shadow registers and puts them back, for GSXStrips (PARALLAX.md §7).
* `GSL_initializeMap` takes `const` pointers: map data in ROM goes in with no cast.

### Per-size quick reference

| | MT2 | MT4 | MT8 |
|---|---|---|---|
| max metatile definitions (incl. reserved #0) | 256 | 256 | 128 |
| definitions table size | ≤ 2 KiB | ≤ 8 KiB | ≤ 16 KiB |
| min map size (w×h) | 272×224 px | 288×224 px | 320×256 px |
| min map size, sideways-only builds | 272×192 px | 288×192 px | 320×192 px |
| `GSL_metatileUpdate` calls per frame | 8 | 4 | 2 |
| engine RAM use | 263 bytes | 319 bytes | 467 bytes |
| engine RAM use, sideways-only builds | 247 bytes | 303 bytes | 435 bytes |

### Raster strips (parallax)

`GSXStrips.lib` runs the raster strips of [PARALLAX.md](PARALLAX.md) - the screen as horizontal bands of tile rows, each scrolled sideways its own way by the line interrupt - straight from the strip table an editor exports (PARALLAX.md §5): four calls, `GSL_stripsInit`, `GSL_stripsUpdate`, `GSL_stripsVBlank` and `GSL_stripsPause` (see [GSXStrips.h](src/GSXStrips.h) and PARALLAX.md §7). A band, or a zone of the playfield, can have colours of its own, changed between two scanlines - water, a cave - and the game can move it up and down the screen while it runs (`GSL_stripsMove`) and change its colours (`GSL_stripsSetColor`). It is a library, linked only when called, and works over any of the three engine builds. `crt0_strips.rel` is an optional `crt0_sms.rel` whose IRQ vector takes the strips' line interrupts without SMSlib's ISR, 44 cycles cheaper each.

### Tile and palette animations

`GSXAnim.lib` plays the animation table of [ANIMATION.md](ANIMATION.md) - tiles whose patterns change in VRAM (every place the map shows them changes at once, wherever the window is) and palette entries whose colours change - straight from the table an editor exports (ANIMATION.md §3): `GSL_animInit`, `GSL_animUpdate` once a frame, `GSL_animVBlank` in the VBlank with a budget - tiles, each animation counting one more, so that it bounds the cycles (ANIMATION.md §5) - and `GSL_animLaunch` for the ones the game starts (see [GSXAnim.h](src/GSXAnim.h) and ANIMATION.md §4). It writes only the tiles whose pattern changes, an animation's tiles together, and what doesn't fit the budget at the next VBlank. It needs nothing else of GSXLib: a game without the map engine can use it.

### Background viewer (editor integration)

The [viewer](viewer/) folder contains four **patchable template ROMs** (the three metatile sizes plus a raw-tilemap variant for backgrounds without metatiles) that let an editor implement a "test background in emulator" button with no compiler involved: the editor injects its exported binaries at fixed ROM offsets and launches the emulator. Since data version 3 a strip table can come along, and the viewers scroll the strips with GSXStrips; since data version 4 an animation table too, played with GSXAnim. See [viewer/VIEWER.md](viewer/VIEWER.md) for the patch contract and a C# integration guide (`patch_rom.py` is the reference patcher implementation).

### Rebuilding the library

```
cd src
make            (or mingw32-make on Windows)
```

This produces the six `.rel` modules (three sizes, full and sideways-only), `GSXStrips.lib`, `GSXAnim.lib` and `crt0_strips.rel` with your local SDCC (4.2.0 or newer required). The copies next to this README are the ones the viewer links.

### Credits and license

Based on Psidum's GSLib 1.0 (C version), generalized for multiple metatile sizes as part of devkitSMS. Same license as GSLib (public domain / Unlicense, see LICENSE).
