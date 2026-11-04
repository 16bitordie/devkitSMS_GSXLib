GSXLib
======

**GSXLib** (General Scroll eXtended Library) is a generalized version of Psidum's [GSLib](../GSLib/README.md) scroll engine for the SEGA Master System, supporting square metatiles of three sizes — selected at **compile time**, so there is zero runtime cost compared to the original library:

| Module | Metatile | Pixels | Notes |
|---|---|---|---|
| `GSXLib_MT2.rel` | 2×2 tiles | 16×16 | generates code *identical* to GSLib 1.0 (verified instruction by instruction); data is byte-compatible |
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

### Per-size quick reference

| | MT2 | MT4 | MT8 |
|---|---|---|---|
| max metatile definitions (incl. reserved #0) | 256 | 256 | 128 |
| definitions table size | ≤ 2 KiB | ≤ 8 KiB | ≤ 16 KiB |
| min map size (w×h) | 272×224 px | 288×224 px | 320×256 px |
| `GSL_metatileUpdate` calls per frame | 8 | 4 | 2 |
| engine RAM use | 263 bytes | 319 bytes | 467 bytes |

### Raster strips (parallax)

`GSXStrips.lib` runs the raster strips of [PARALLAX.md](PARALLAX.md) - the screen as horizontal bands of tile rows, each scrolled sideways its own way by the line interrupt - straight from the strip table an editor exports (PARALLAX.md §5): four calls, `GSL_stripsInit`, `GSL_stripsUpdate`, `GSL_stripsVBlank` and `GSL_stripsPause` (see [GSXStrips.h](src/GSXStrips.h) and PARALLAX.md §7). It is a library, linked only when called, and works over any of the three engine builds. `crt0_strips.rel` is an optional `crt0_sms.rel` whose IRQ vector takes the strips' line interrupts without SMSlib's ISR, 44 cycles cheaper each.

### Background viewer (editor integration)

The [viewer](viewer/) folder contains four **patchable template ROMs** (the three metatile sizes plus a raw-tilemap variant for backgrounds without metatiles) that let an editor implement a "test background in emulator" button with no compiler involved: the editor injects its exported binaries at fixed ROM offsets and launches the emulator. Since data version 3 a strip table can come along, and the viewers scroll the strips with GSXStrips. See [viewer/VIEWER.md](viewer/VIEWER.md) for the patch contract and a C# integration guide (`patch_rom.py` is the reference patcher implementation).

### Rebuilding the library

```
cd src
make            (or mingw32-make on Windows)
```

This produces the three `.rel` variants, `GSXStrips.lib` and `crt0_strips.rel` with your local SDCC (4.2.0 or newer required). The copies next to this README are the ones the viewer links.

### Credits and license

Based on Psidum's GSLib 1.0 (C version), generalized for multiple metatile sizes as part of devkitSMS. Same license as GSLib (public domain / Unlicense, see LICENSE).
