# gsxlib_line_colors

**A measuring ROM: how many palette colours can change in the middle of the screen without a trace?** A band or a zone with colours of its own (a river's water, a flooded floor, a cave below ground) needs the CRAM rewritten between two scanlines, from the line interrupt. The VDP is drawing meanwhile, so this ROM asks three things, on an emulator or a console: where on a line does a colour written show, how many fit where nobody sees them written, and what hides the rest.

## The cut test

The card's columns show the N colours being changed, a pixel each, side by side: all blue above the cut, all yellow below it (for the sprites' colours: red and white). So:

* **a straight edge between two flat colours** is a clean cut;
* **specks of the other colour on the edge** are colours that arrived late, or early;
* **vertical blue lines all the way down** are colours that never arrived: the VDP lost the write.

The three red columns are sprites, whose colours don't change there: they show what each method does to sprites in general.

## The screens

Button 1 goes to the next one, button 2 back. The second line of the text says what Emulicious shows; the pictures are in [emulicious.png](emulicious.png) and, for the maps, [emulicious_maps.png](emulicious_maps.png).

| | Method | What it does | In Emulicious |
|---|---|---|---|
| 1 | RULER COLOUR | one colour changed and put back on every line, each line 2 cycles later than the one above | a staircase, steps 32 pixels wide |
| 2 | RULER DISPLAY | the same with the display turned off and on | a smooth slope, with a little black where it comes back on |
| 3 | OUTI | 3 colours in one go, at the end of the line | clean |
| 4 | OUTI, sprites | the same with 3 sprite colours | clean |
| 5 | OUTI | 4 colours | the 4th is late: blue specks at the left of the first line |
| 6 | OUTI | 14 colours | most are lost: blue lines all the way down |
| 7 | LINES | 12 colours, 3 at the end of each line | 4 lines going from blue to yellow, nothing lost |
| 8 | BLANK | the display off for one line, 9 colours written meanwhile | one green line (the backdrop colour) with a few 1-pixel dots, and everything right below it |
| 9 | BLANK, sprites | the same with sprite colours, unsynchronised, the cut moving up and down | the green line moving, steady |
| 10 | APART | 6 colours that aren't side by side in the palette, 2 a line | 3 lines going from blue to yellow |
| 11 | BLANK APART | 4 colours that aren't side by side, the display off for one line | one green line |
| 12, 13 | MAP COLOURS | 32 cuts of 3 colours, each a cycle later than the one above: phases 172-203 and 204-235 | rows 172-177 and 184-193 wrong |
| 14, 15 | MAP COLOURS | the same with the colours 20 cycles apart instead of 16 | rows 184-189 wrong |
| 16, 17 | MAP DISPLAY | 32 lines blanked, the display back on a cycle later each: phases 172-203 and 204-235 | every sprite in place; the picture shows at the right up to 190 |

## The maps

The first eleven screens each try one setting; a map tries 32, so one photo of it is a whole measurement. The number at the left is the phase of its row, a row every 4 lines.

* **MAP COLOURS**: a good row is yellow, white and red. Each colour written is a different one, so a bad row says what happened: white where yellow goes is a second write that ran over the first; blue is a colour that never arrived.
* **MAP DISPLAY**: under each green line, the eight red columns are the line's eight sprites, in their order. A gap under the green line is a sprite the VDP had no time to load.

The maps don't count from the interrupt, which leaves `halt` 0-3 cycles late, but from the V counter's edge, which they find to the cycle: every frame is the same, and nothing should flicker except a row right on a limit. Their phases are not the other screens' to the cycle (the interrupt comes 2 cycles after the edge, and `halt` lets it in 0-3 later: phase 203 is 205-208 on a map); SYNC says how it comes to the edge on the machine, 34-37 on both measured.

Up/Down pick a setting and Left/Right change it: the number of COLOURS, how many PER LINE (LINES only), the PHASE, the SYNC, the TARGET (the background's colours or the sprites') and MOVE (the cut goes up and down).

**PHASE** is when the first colour is written, or the display turned off: cycles from the start of the acceptance of the interrupt on the line before the cut to the end of the `OUT`, as [gsxlib_line_timing](../gsxlib_line_timing/README.md) counts them. LAST is when the last one is. A line takes 228 cycles, 342 pixels' worth, and shows 256 of them.

**SYNC ON** takes the interrupt two lines before the cut and sleeps (`ei : halt`) till the next: 0-3 cycles of jitter, for up to a line of CPU. **OFF** takes the one on the line before directly, up to ~22 cycles late: as long as the main loop's instruction takes to end.

## How to measure

1. Go through the first 11 screens and note which don't show what the text says, and how they differ.
2. Take a photo of each map, 12 to 17 (button 2 from the first screen goes straight to the last).

Write down the console (SMS 1 or 2, Mega Drive with an adapter...) and its region.

## Results

**The answer: 3 colours, side by side in the palette, change between two lines without a trace**, sent with three `OUTI` in a row, the first at phase 203 after a `halt`. More take 3 a line, a line each. One or two don't even need the `halt`. All of it on a Master System 2 (NTSC), 2026-12-31.

### The console is not Emulicious

| Screen | Emulicious | Master System 2 |
|---|---|---|
| 1, 5, 8, 9, 10 | as in the picture | the same |
| 2 | black for up to ~16 pixels after the display comes on | rubbish of several colours there, and sprites that flicker |
| 3, 4, 6, 7, as first tried: phase 198 | the first 3 colours in | the third flickers between arriving and not. They are at 203 now, on the maps' clean rows |
| 11 | every sprite below the line | the first two missing on the next line, the third flickering |
| 12, 13: good rows | 178-183, 194-235 | 180-189, 202-211, 218-227 |
| 14, 15: good rows | 172-183, 190-235 | 172-189, 194-211, 214-223, 230-235 |

### When a colour goes in

The VDP carries out the CPU's writes only in the few accesses to its memory it leaves free, and between two lines it is busy loading the next one's sprites. "Mask of Destiny" listed them all, on a Mega Drive in mode 4 with a logic analyser ([SMS Power](https://www.smspower.org/forums/16485-GenesisMode4VRAMTiming)): 4 free, 12 for sprites 0-3, 5 free, 12 for sprites 4-7, 2 free, 8 for the sprites' lines, then one free every 16 while the picture is drawn. Emulicious goes by them too. The console adds that **a write needs ~5 cycles before the access it goes in**; till then it waits, and one that comes meanwhile takes its place.

[check/slots.py](check/slots.py) is that as a model, and it gives **all 128 rows of the four colour maps as the console showed them**. The free accesses it puts between two pictures come at phases 211-217, 234-235 and 249: three groups, so three colours, and never four. By it, clean cuts are:

| Colours | Cycles apart | First one, on a map | Room | `halt` |
|---|---|---|---|---|
| 1 | | 190-243 | 54 | not needed |
| 2 | 24 | 190-219 | 30 | not needed |
| 3 | 16 (`OUTI`) | 202-211 | 10 | needed |
| 4 | | none | | |

An interrupt taken directly comes up to ~22 cycles late, one taken from `halt` 0-3: hence the last column.

### The display off for a line

It takes any colours, but the console needs the display back on well before it loads each sprite of the next line, ~28 cycles:

| Sprite of the line | 0, 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|
| Display on by phase | before 172 | 174 | 178 | 189 | 193 | 197 | 201 |

The picture ends at ~192. So a covered line either shows the picture at its right end or leaves the next line without its first five sprites or more; from phase 204 on, the line after that one loses some too. Emulicious shows every sprite at all of them. **3 colours a line does the same job and leaves the sprites alone.**

## The headless check

`check/check.py` runs the ROM on ONIKIRI's `smsprof` and times every write: 176 settings and 10 maps, each at the cycle the screen says, and a cut moving over lines 72-184 without a wrong frame. It checks the program, not the picture: what a write looks like is what the ROM is for, and what `check/slots.py` foretells.

```
set SMSPROF=<ONIKIRI's tools/profile>
python check/check.py
python check/slots.py       (needs nothing: the model against the console's maps)
```

## Building

```
make            (or mingw32-make on Windows)
```

It links SMSlib's locally compiled `src/SMSlib.lib` (which `build_all` builds): the distributed one predates SDCC's sdcccall(1) default, and the link stops on the clash. `tests.h` lists the screens; the run itself is Z80 code that `buildRun` (main.c) writes in RAM, padded to the cycle, so that any method can be tried at any phase.
