# gsxlib_strips_test

**A checking ROM for GSXStrips** ([PARALLAX.md §7](../../GSXLib/PARALLAX.md)): the strips runtime over a set of strip tables - version 1 (tile rows, each mode) and version 2 (strips on any line, gradients in each mode, waves and tapered waves, a value every line or every 2, colours of their own, the edge cases of the line counter's chain, the most a table holds, and a table for each thing it must refuse) - over a plain pattern of bars, the window's x on a fixed script: steps both ways, stops, the biggest step, jumps short and long. GSXStrips needs no map, only the window's x, so the ROM writes the name table once and moves nothing but the strips.

The script is fixed so a headless run can follow every frame: ONIKIRI's `smsprof` runs this ROM against a model of GSXStrips written in Python, integer for integer, and checks, frame by frame, the lines the counter runs out on, every count, every scroll value and every colour the VBlank and the interrupts write, and when each is written (a scroll must show from the next line: well within the ~224 cycles measured by [gsxlib_line_timing](../gsxlib_line_timing/README.md); the colours must go in between two lines of the picture, by the model of the console's VDP that [gsxlib_line_colors](../gsxlib_line_colors/README.md) measured); against the ideal worked out on its own from each table, that every gradient's first and last lines are exact and those between within a pixel, and every wave's within a pixel or two of the sine of its line's height; and that GSL_stripsInit answers each table as the model does.

| # | Table | |
|---|---|---|
| 0 | v1: three bands of sky over the playfield | ONIKIRI's |
| 1 | v1, modes 1 and 2 | drifting |
| 2 | v2 slices: strips on lines 1, 2, 5, 9, 50, 51, 100; the one on 50 a gradient one line tall | one value |
| 3 | v2 gradient with the camera, 1/8 to 1:1 | layers |
| 4 | v2 gradient of own speeds, every 2 lines | flow |
| 5 | v2 gradient over the stage ending still, with a wave | |
| 6 | v2 wave at the stage's speed, to the bottom | water |
| 7 | v2 gradient from line 0, every 2 lines | the chain's dummy on line 0 |
| 8 | v2 strip on line 1, the next on 10 | a dummy after the first |
| 9 | v2 all at once: 123 interrupts | |
| 10 | v2, the most: 16 strips, 8 gradients (each mode, rising, falling, past 0), a wave of 31 px and 2 lines, a strip on line 191 | |
| 11 | v2 a lake: a gradient with a tapered wave, 0 to 4 px | water |
| 12 | v2 tapered wave, 5 px to 0, its crests up, every 2 lines, on a strip that drifts | |
| 13 | v2 two tapered waves, their crests a third of a turn a frame and more | the shorter way round |
| 14-15 | v2 a tapered wave and a plain one, either first (14: to the byte, the room the plain one leaves) | |
| 16 | v2 tapered wave, 0 to 4 px on 89 lines | the whole room, to the byte |
| 17 | v2 tapered waves: the tallest, on 2 lines, its crests half a turn a frame; one that stands still | |
| 18 | v2 tapered waves of one value | none at all |
| 19 | v2 colours: a playfield and its water, three colours | a cut the CPU sleeps for |
| 20 | v2 two colours a cut, four of them, one under a strip with a value a line | cuts it takes as they come, but that one |
| 21 | v2 stairs: three lines of colours, two and four, sprites' too, on strips with a value a line and every 2 | the scrolls written on the way |
| 22 | v2 foam two lines tall over the water, a strip with no colours on the lines of theirs; then cuts 4 lines apart | one run; strips that only move together |
| 23 | v2 cuts on lines 4 and 191, strips on every line above the first | the first line there can be one on, and the last |
| 24 | v2 the most colours: the whole palette on three strips, and a run down to the bottom | |
| 25-27 | too many interrupts (140 lines a value each), waves (3), gradients (9) | refused |
| 28-31 | lines: not ascending, not from 0, v1 row 24, line 192 | refused |
| 32-34 | flags: mode 3, one there is none of, a v2 flag in a v1 table | refused |
| 35-37 | count: none, 9 in v1, 17 | refused |
| 38-40 | a wave: no amplitude, 32 px, 1 line long | refused |
| 41-47 | a tapered wave: no wave, no amplitude at either end, 32 px, three waves, a byte over the room by itself and beside a plain one, 128 values | refused |
| 48-58 | colours: none on the top strip, on line 3, no lines of them, 12, an entry past the palette, one with a bit there is none of, two colours on a strip of two lines and on the top one, a cut before the last line of the one above, one past the bottom, more than there is room for | refused |
| 59 | the playfield alone | nothing to run |

The camera starts at x = 40000, so that each init's first update - a jump from 0 - is longer than 32767 px, and the script jumps 200, 157 and 35000 px both ways: a jump goes the whole way between the two x, 0..65535.

Nothing in the ROM moves a strip or changes one of its colours: `fuzz.py` asks for that from outside, by poking `moveAsked` and `colorAsked`, and for frames that take too long, by poking `busy`.

Controls: **button 1** the next table, **button 2** the camera scripted or on Left/Right (Up held: 8 px a frame). The table's number shows top left, and GSL_stripsInit's answer when it refused it (`E` and the code).

## Building

```
make            (or mingw32-make on Windows)
```

It links `GSXLib/src`'s `GSXStrips.lib` and `crt0_strips.rel` (build them first: `make` in `GSXLib/src`) and SMSlib's locally compiled `src/SMSlib.lib`.

## Checking it headless

`check/` runs the ROM on ONIKIRI's `smsprof` (its `tools/profile/smsprof.py`, a headless Master System that needs the `z80` package: `pip install z80`). Set `SMSPROF` to the folder it is in, then, from `check/`:

| Script | |
|---|---|
| `python check.py` | every table against the model, frame by frame, and against the ideal: `all as modelled`, or the first frame off and what was |
| `python fuzz.py [tables] [frames each] [seed]` | tables at random, good ones and ones with something wrong, poked into the ROM's RAM: the same checks, and that `GSXLib/viewer/patch_rom.py` refuses what `GSL_stripsInit` does, and only that. Their strips move meanwhile, up to three moves a frame and some to where they can't, their colours change, and some frames come late |
| `python cost.py` | cycles a frame, table by table: the update moving (the most is a jump's) and still, the line interrupts |
| `python movecost.py [table ...]` | cycles a move takes, table by table: made and refused, the first one and the ones that follow it |
| `python jumpcost.py [table ...]` | cycles each jump of the script takes |
| `python prof.py [table]` | where the update's cycles go, function by function |
| `python viewer.py` | the same check, frame by frame, of `GSXLib/viewer`'s templates patched with a map and strip tables, the camera on the pad |

`model.py` is GSXStrips modelled in Python integer for integer - what `GSL_stripsInit` makes of a table, what each `GSL_stripsUpdate` and `GSL_stripsVBlank` leave for the line interrupt - and `lockstep.py` holds a ROM against it. A change to `GSXStrips.c` that changes what it does goes in the model too, or `check.py` says where they part.
