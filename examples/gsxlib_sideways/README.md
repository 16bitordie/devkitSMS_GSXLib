# gsxlib_sideways

GSXLib's **sideways-only modules** (`GSXLib_MTn_H.rel`, see the [GSXLib README](../../GSXLib/README.md#sideways-only-builds)) on a stage one screen tall. The window stays at y 0 and a column is the screen's 24 rows, so a map 192 px tall needs no rows of padding. The map is the [gsxlib_scroll](../gsxlib_scroll/README.md) example's, cut to its top 192 px at startup: copied to RAM with its header saying so (a game would export it one screen tall). The same `main.c` builds against the three metatile sizes, and once more, with `FULL_ENGINE`, against the full modules, on the map padded to their minimum height by repeating its last row: the reference the check compares with.

| ROM | engine | map |
|---|---|---|
| `gsxlib_sideways_mt2.sms` | `GSXLib_MT2_H.rel` | 64×12 metatiles of 16 px |
| `gsxlib_sideways_mt4.sms` | `GSXLib_MT4_H.rel` | 32×6 metatiles of 32 px |
| `gsxlib_sideways_mt8.sms` | `GSXLib_MT8_H.rel` | 16×3 metatiles of 64 px |
| `gsxlib_sideways_mtN_full.sms` | `GSXLib_MTN.rel` | the same, padded to 14, 7 or 4 rows |

Controls: D-Pad left/right to scroll (hold button 1 for 8px/frame turbo), button 2 to jump 251 px on, the screen redrawn with the display off. The border shows the engine's cost as raster bands, as in gsxlib_scroll: red for `GSL_scroll`, blue for `GSL_VBlank`. Next to the `_full` ROM, the bands of a frame that brings a column in are a fifth shorter.

`make` builds the six ROMs from the distributed modules next to GSXLib's README.

## The check

`check/check.py` runs each size's two ROMs on ONIKIRI's headless `smsprof` (set `SMSPROF` to the folder of its `smsprof.py`; it needs `pip install z80`) with the same pad, round by round of the main loop: scrolls both ways at 1 and 8 px a frame, against both ends of the map, and jumps. At every round the screen - the name table's rows 0-23 but a column wholly under the left 8 px mask, the palette and the scroll registers - must be the same in both, and the window where the pad puts it, worked out from the pad alone. It also times the calls, each to the band colour set after it, and the redraws to the display turned back on (cycles):

```
650 rounds each, the pad the same; x goes 0..768
                      screens  scroll, column  VBlank, column  scroll, none  VBlank, none   redraws
MT2 full                                4,595           2,970           360           433   206,687
MT2 sideways-only     651/651           3,770           2,291           315           406   177,267
MT4 full                                4,043           2,966           360           433   174,107
MT4 sideways-only     651/651           3,158           2,291           315           406   149,195
MT8 full                                4,347           2,966           360           433   160,915
MT8 sideways-only     651/651           2,834           2,291           315           406   137,987
the same screens throughout
```
