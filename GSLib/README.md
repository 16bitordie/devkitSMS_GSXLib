GSLib
=====

**GSLib** (General Scroll Library) is a general purpose 8 way scrolling engine for the SEGA Master System, originally written by **Psidum** and released for use in games and demos, both as Z80 assembly and as a C library. This folder contains the C version of GSLib 1.0, ready to be used with devkitSMS/SMSlib.

Main features:

 * 16×16 pixel metatiles
 * smooth 8 way scrolling
 * tile and metatile lookup at any given map (x,y)
 * support for updating metatiles on screen (think collected rings/coins or destructible environments)

The original repository (which also includes the assembly version of the library and the **UGT** Java application that assists in creating the required scrolltable/metatiles data) is at https://github.com/sverx/GSLib - additional documentation and discussion can be found in [this SMS Power! forum thread](http://www.smspower.org/forums/16800-GeneralScrollEngineLibraryGSLib).

### How to use GSLib in your program:

* include `GSLib.h` in your sources
* compile your program as usual
* link `GSLib.rel` after your code (and before/after the SMSlib library, the order between the two doesn't matter), for instance:

```
  sdcc -o your_program.ihx -mz80 --no-std-crt0 --data-loc 0xC000 crt0_sms.rel your_program.rel GSLib.rel SMSlib.lib
```

A typical program skeleton looks like this:

```c
#include "SMSlib.h"
#include "GSLib.h"

void main (void) {
  /* load your tiles and palette using SMSlib functions, then: */
  GSL_initializeMap (&scrolltable, &metatiles);
  GSL_positionWindow (0, 0);
  GSL_refreshVDP ();
  SMS_displayOn ();

  for (;;) {
    /* during active display: read input, run your game logic and
       request the scroll the game requires (-8 to +8 pixels each axis) */
    GSL_scroll (dx, dy);

    SMS_waitForVBlank ();
    /* as soon as VBlank starts, write the pending updates to the VDP */
    GSL_VBlank ();
  }
}
```

See the `examples/gslib_scroll` example in this package for a minimal complete program, and `examples/gslib_demo` (Psidum's original demo) for a small playable game showing collisions, runtime map updates, sprites and music. Read `GSLib.h` for the complete commented API.

### Function reference:

| function | description |
| :------- | :---------- |
| `GSL_initializeMap(st,mt)` | initialize the engine with a scrolltable and a metatile table |
| `GSL_positionWindow(x,y)` | position the visible window inside the map (map pixel coordinates) |
| `GSL_refreshVDP()` | redraw the whole screen (call once after positioning the window) |
| `GSL_scroll(dx,dy)` | request a scroll of -8..+8 pixels on each axis (call during active display) |
| `GSL_VBlank()` | write pending updates to the VDP (call right when VBlank starts) |
| `GSL_metatileLookup(x,y)` | get the address of the metatile containing map pixel (x,y) |
| `GSL_tileLookup(x,y)` | get the nametable entry at map pixel (x,y) |
| `GSL_metatileUpdate()` | redraw on screen the last looked-up metatile (after you modified a RAM scrolltable) |
| `GSL_metatileUpdateCustom(x,y,offset)` | redraw a metatile by coordinates/offset, no lookup needed |
| `GSL_getCurrentX()` / `GSL_getCurrentY()` | current window position |
| `GSL_getMapWidthInPixels()` / `GSL_getMapHeightInPixels()` | map size in pixels |
| `GSL_getMapWidthInMetatiles()` / `GSL_getMapHeightInMetatiles()` | map size in metatiles |
| `GSL_getScrolltableSize()` / `GSL_getScrolltableAddress()` | scrolltable details |
| `GSL_getCollisionCount()` | number of 'collision' metatiles (as declared in the metatile table) |

### Data formats:

The engine works with two data structures (the UGT application from the original repository can generate them for you):

**Scrolltable**: a 13 bytes header followed by one byte per metatile, left to right, top to bottom:

| offset | size | content |
| :----- | :--- | :------ |
| 0 | word | scrolltable size in bytes (width × height in metatiles) |
| 2 | word | map width in metatiles |
| 4 | word | map height in metatiles |
| 6 | word | map width in pixels |
| 8 | word | map height in pixels |
| 10 | word | vertical addition (map width in metatiles × (192/16 + 1)) |
| 12 | byte | option byte |
| 13 | ... | metatile IDs, *stored in preprocessed form* (see below) |

each metatile ID in the scrolltable is stored in a preprocessed form for speed: `((id << 3) & 0xF8) | ((id >> 5) & 0x07)`

**Metatile table**: each metatile is 8 bytes (its 2×2 nametable entries as 4 little-endian words, left to right, top to bottom). Entry #0 of the table is reserved and acts as the table header:

| offset | size | content |
| :----- | :--- | :------ |
| 0 | word | table size in bytes |
| 2 | byte | reserved |
| 3 | byte | collision count |
| 4 | dword | reserved |
| 8 | ... | metatile #1 onwards, 8 bytes each |

The scrolltable you pass to `GSL_initializeMap` can be in ROM (if the map doesn't need to change) or copied to RAM first, if you plan to modify it at runtime and reflect the changes on screen with `GSL_metatileUpdate`.

### Notes and requirements:

* the library uses 263 bytes of RAM and assumes the standard nametable location (0x3800) used by SMSlib
* `GSL_VBlank()` writes to the VDP without further synchronization, so it *must* run during the vertical blanking period: call it right after `SMS_waitForVBlank()` and before any heavy processing
* don't mix GSLib scrolling with SMSlib's `SMS_setBGScrollX/Y` calls: the engine drives the hardware scroll registers itself
