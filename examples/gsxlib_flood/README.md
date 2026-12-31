# gsxlib_flood

**Strips with colours of their own, and a stage that floods.** One screen, one map, one palette of ten colours - and [GSXStrips](../../GSXLib/PARALLAX.md) cutting the screen in six, each strip with the colours it changes and the first three at speeds of their own. The water comes up and goes down as the game runs, over the aqueduct's own tiles: what is under it looks it, down to the crates, half and half.

![The water low and high, in Emulicious](emulicious.png)

| Strip | Lines | Speed | Colours it changes |
|---|---|---|---|
| 0 the top of the sky | 0-23 | 1/8 | none: the ones every VBlank puts back, nine |
| 1 purple sky | 24-47 | 1/4 | two |
| 2 pink sky | 48-71 | 1/2 | two |
| 3 the aqueduct | from 72 | the stage's | two |
| 4 foam | two lines, from 84 to 186 | the stage's | six, all white: three on each line |
| 5 the water | to the bottom | the stage's, and a wave | six of the stage's and three of the sprites': three on each of its first lines |

The first three are the parallax bands there have always been. The last three are **zones of the playfield**: they move with it, so they can cut across whatever the stage has there. (The wave is another matter: its rows have to repeat every 256 px, as those of any strip that doesn't move exactly as the playfield does, and here all of them do.)

## Controls

* **Left/Right**: along the stage.
* **Up/Down**: the water, a line a frame. Till then it comes and goes by itself.
* **Button 2**: the wave on every other line, on every line, or none.
* **Button 1**, held: the main loop takes three frames for each. Everything goes slower, and the strips and their colours stay where they are.

## How it does it

The strip table is in `main.c` (`STRIPS`), as [PARALLAX.md §5](../../GSXLib/PARALLAX.md) describes it: an editor would export it. Then, each frame:

```c
GSL_scroll(dx, 0);
if (wanted != level && GSL_stripsMove(FOAM, 2, wanted) == GSL_STRIPS_OK)   /* the foam and, with it, the water */
  level = wanted;
GSL_stripsUpdate(GSL_getCurrentX());
/* ...sprites... */
SMS_waitForVBlank();
GSL_VBlank();
GSL_stripsSetColor(WATER, 3, glint);                                       /* now and then: another colour */
GSL_stripsVBlank();
```

The foam and the water start two lines apart, so their colours are one run of five lines, and they only move together.

With the water at its highest, all of the program takes at the most 37% of the frame with still water, 49% with a wave on every other line and 59% with one on every line.

## On a console

Emulators are easier to please than a VDP when the palette changes in the middle of the screen ([gsxlib_line_colors](../gsxlib_line_colors/README.md)), so this was looked at on the real thing: on a Master System 2 (31 December 2026) all of it is as it should be. What to look at on another:

1. **The water's surface**: two white lines, straight and still, with no dots of other colours. Below them, every colour is the water's, all the time: one that didn't arrive would flash between its dry and its wet self all the way down.
2. **The edges of the sky's bands**: clean lines.
3. **The water on the move**, by itself and by hand, slowly and all the way: nothing flashes or jumps at any height.
4. **Button 1 held**: slower, and as steady.
5. The same with each of the three waves (button 2).
6. **The crates**: half dry, half wet, the change on the surface.

## Building

```
make            (or mingw32-make on Windows)
```

It links GSXLib's distributed modules and SMSlib's locally compiled `src/SMSlib.lib` (which `build_all` builds). `make_stage.py` draws the stage and the sprites and writes `stage.c` and `stage.h`; with a name, it also writes a picture of the screen, to try colours without building anything: `python make_stage.py preview.png 150`.

## Checking it headless

`check/check.py` runs the ROM on ONIKIRI's `smsprof` with the pad on a script, against the model of GSXStrips of [gsxlib_strips_test](../gsxlib_strips_test/README.md): every scroll, count and colour of every frame, and when each is written; besides, that no move is refused, no frame late, and the VBlank's work over in time.

```
set SMSPROF=<ONIKIRI's tools/profile>
python check/check.py
```
