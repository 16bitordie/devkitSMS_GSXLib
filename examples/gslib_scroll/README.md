# gslib_scroll

An 8-way scrolling example using [GSLib](../../GSLib/README.md), the General Scroll Library by Psidum.

This is a C/SMSlib port of the assembly example included in [Psidum's original GSLib repository](https://github.com/sverx/GSLib): use the D-Pad to scroll around a 1024×576 pixels (64×36 metatiles of 16×16 pixels) Phantasy Star inspired map.

The interesting parts:

* `GSL_initializeMap()` + `GSL_positionWindow()` + `GSL_refreshVDP()` set up the engine and draw the initial screen
* once per frame, *during active display*, `GSL_scroll(dx,dy)` tells the engine how many pixels to scroll (-8..+8 on each axis) and prepares the buffers
* right after `SMS_waitForVBlank()` returns, `GSL_VBlank()` writes the buffered updates (new rows/columns of the map and the hardware scroll registers) to the VDP

`assets.c` contains the tiles, the palette, the scrolltable and the metatile definitions, converted verbatim from the resources of the original example (the graphics are Phantasy Star rips used by the original demo - replace them with your own assets in a real project!). See the data formats section in the [GSLib README](../../GSLib/README.md) for how these tables are laid out.

## Building

```
make
```

(on Windows without GNU make you can use `mingw32-make`)

This produces `gslib_scroll.sms`, which you can run on any Master System emulator (Emulicious, MEKA, Mednafen...) or real hardware.
