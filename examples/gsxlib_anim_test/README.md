# gsxlib_anim_test

**A checking ROM for GSXAnim** ([ANIMATION.md §4](../../GSXLib/ANIMATION.md)): the tile and palette animation runtime over a set of animation tables - loops, ping-pong turns, animations made once, delays, animations the game launches (and launches again), tiles that stay as they are, budgets the tiles don't fit in (and an animation alone over its budget), the most a table holds, and a table for each thing `GSL_animInit` must refuse - over a screen of tiles 0-447, each with a pattern of its own.

The tables are written by [check/tables.py](check/tables.py), which holds a reference encoder of the format (ANIMATION.md §3): `python check/make_tables.py` writes `tables.c` and `tables.h` from it. [check/model.py](check/model.py) is a model of GSXAnim in Python, VBlank for VBlank, and [check/check.py](check/check.py) runs this ROM on ONIKIRI's `smsprof` (set `SMSPROF` to its folder; it needs the z80 package) and checks, after every VBlank, the whole of VRAM and CRAM against the model - what they held when the table was set up, and what the model writes since - the tiles `GSL_animVBlank` says still wait, and what `GSL_animInit` answers. It also fits the cycles each call takes to what it did (ANIMATION.md §5).

[check/viewer.py](check/viewer.py) runs GSXLib's [viewer](../../GSXLib/viewer/VIEWER.md) templates the same way: each patched by `patch_rom.py` with a map of the tiles and one of these tables (and once after a strip table), the camera scrolling in turbo both ways at once - a column and a row every VBlank, the viewer's heaviest - and button 2 launching. After every `GSL_animVBlank` the tiles in VRAM and the CRAM must be the model's, the first frames written with the display off, and the VBlank's writes over before the display starts again, with the budget the viewer reads from the V counter; then the screen a refused table stops at, and the tables `patch_rom.py` refuses.

| # | Table | |
|---|---|---|
| 0 | a loop of 4 frames on 2 tiles; a rotation of 3 colours apart | |
| 1 | ping-pong on 3 tiles with a delay; a sprite-palette sequence, ping-pong | |
| 2 | animations made once: one loop, one ping-pong with a delay; a palette one | |
| 3 | tiles some frames leave as they are, frames shown by two steps | only what changes is written |
| 4 | first frames there already (`SHOWN`), one the game starts | nothing written at the start |
| 5 | animations the game launches, again while they play, and one that started on its own | |
| 6 | a budget of 3, changed to 1, 0, 5 and 2 (an animation takes its tiles and one more); an animation of 8 tiles | whole, in the order they changed; the one over the budget in pieces |
| 7 | the most: 16 tile animations on 64 tiles, 8 palette ones | |
| 8 | the tileset at VRAM tile 256 | |
| 9 | still ones: a single frame, a 255-tick step after a 255-tick delay | |
| 10 | a long turn: ping-pong of 64 frames, 126 steps | |
| 11 | patterns two animations share | |
| 12 | tiles apart and given out of order: runs that split and join, a budget of 2 (a tile a VBlank) | |
| 13-24 | refused: the version, 17 tile animations, 9 palette ones, 65 tiles in two and in one, no steps, a step of 0 ticks, unknown flags, 17 entries, runs that don't add up; and a table with nothing at all | |
| 25 | an animation of two runs of 4 tiles apart, a budget of 7 and others: one call writes a run whole and part of the next | the first run waiting moves on to that one |
| 26 | three animations of runs of 1 and 2 tiles apart, the budget changing every 25 frames | runs split every way |

Controls: button 1 the next table, button 2 launches its animations one by one. The table's number shows top left, and `GSL_animInit`'s answer after an E when it refused it.

```
python check/make_tables.py
make            (or mingw32-make on Windows)
SMSPROF=<ONIKIRI>/tools/profile python check/check.py
SMSPROF=<ONIKIRI>/tools/profile python check/viewer.py     (the viewer's templates built first)
```
