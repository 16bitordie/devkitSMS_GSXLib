# GSXLib animation — tile and palette animations, and their table

Scenery that moves without moving: a lantern's flame, grass in the wind,
water that shimmers, a waterfall. Two kinds, both cheap for the console and
both independent of the map engine:

* a **tile animation** rewrites tiles' patterns in VRAM. Every place the
  map shows those tiles changes at once, wherever the window is: nothing in
  the name table changes, and scrolling never has to know;
* a **palette animation** rewrites palette entries in CRAM: everything
  drawn in those colours changes.

An editor (MasterTile) exports them as an **animation table** (§3), and
**GSXAnim** (§4) plays it: it counts the frames, and in the VBlank writes
what changed - the tiles whose pattern changed and nothing else, up to a
budget the game sets, frame by frame.

## 1. The model

Time goes in **ticks**, a tick being a frame of the game: one VBlank, 1/60 s
on an NTSC console and 1/50 s on a PAL one. Durations are ticks, so the same
table plays 5/6 as fast on a PAL console, as everything else in the game.

An animation has **frames**, and goes through them in **steps**: each step
shows a frame for a duration (1 to 255 ticks). Its steps are a **turn**:

* **looping**: after the last step, the first again;
* **ping-pong**: written out as steps, up and back down without repeating
  the ends - frames 0 1 2 3 make the turn 0 1 2 3 2 1, which loops;
* **once**: the turn is made once, and the last step's frame stays.

Tick 0 is the first the animation is shown: it shows its first step's frame
through its **delay** (0 to 255 ticks) and that step's duration, then each
step for its own. An animation **started by the game** shows its first frame
and waits there until the game launches it; launching it - or one that
started on its own - starts it over, from that tick, as from tick 0.

A **tile animation** drives some tiles: each of its frames gives each of
them a pattern. Going from a frame to another, the tiles whose pattern
differs are written, the rest not.

A **palette animation** drives some palette entries - of the background
palette or the sprites', side by side or apart, each once: each of its frames
gives each of them a colour. A frame change writes all its entries.

The editor works the frames out: a rotation of colours (each entry takes the
next one's colour, step after step) is its frames written out, one per step
of the rotation, and so is a sequence of colour frames.

## 2. Hardware constraints

* VRAM and CRAM take writes at full speed in the VBlank (and with the
  display off); during the active display, at most one byte every ~26
  cycles. GSXAnim writes in the VBlank only.
* A tile is 32 bytes: its VRAM address (two control port writes) and the 32
  bytes. A palette entry is a byte; side-by-side entries share an address.
* The NTSC VBlank is 70 lines, 15,960 cycles (PAL: 121 lines, 27,588), and
  the game spends some of it first: GSXLib's `GSL_VBlank` (a column of the
  map ~2,300 to 3,000 cycles), the sprites' table, sprite tiles it streams.
  What is left decides how many tiles a frame can take - the budget the game
  passes to `GSL_animVBlank` (§4; §5 has the cycles a budget takes).

## 3. The animation table (version 1)

One blob, the editor's export, which the game can keep in any bank: GSXAnim
reads it whenever it runs, so it must be mapped then (§4). Every offset is
from the table's first byte, so the table can go anywhere. Words are
little-endian.

| Offset | Size | Field |
|---|---|---|
| 0 | byte | `0xA1`: an animation table, version 1 |
| 1 | byte | `T`: tile animations, 0..16 |
| 2 | byte | `P`: palette animations, 0..8 |
| 3 | byte | 0 |
| 4 | word × (T + P) | each animation's offset: the T tile animations, then the P palette animations. An animation's place in this list (0..T+P-1) is its **number**, which the game launches it by |

A **tile animation**:

| Size | Field |
|---|---|
| byte | `flags`: bit 0 `ONCE` (the turn is made once; else it loops), bit 1 `BY_GAME` (it waits on its first frame until the game launches it), bit 2 `SHOWN` (the tiles hold its first frame already: nothing to write at the start); bits 3-7 0 |
| byte | `delay`: ticks, 0..255 |
| byte | `K`: the tiles it drives, 1..64 |
| byte | `S`: the steps of its turn, 1..255 |
| word × K | each tile's place in VRAM, in bytes, counted from the tileset's first tile: the tile's number × 32 (0..511 × 32) - ascending |
| word | the offset of the runs of all its tiles |
| 5 bytes × S | each step: its `duration`, 1..255 ticks (byte), its frame's offset (word), and the offset of the runs of its tiles that change (word) |

A **frame** of a tile animation is K × 32 bytes: each tile's pattern, in the
order of the tiles. A **pattern** is 32 bytes, as the VDP keeps a tile: row
by row, 4 bytes a row, one per bit plane.

**Runs** are a byte, their count (0..K), then a pair of bytes each: the
first tile of the run (its place among the K, 0..K-1) and its tiles - tiles
side by side in VRAM, each run as long as it can be, in order. A step's runs
are its tiles whose pattern differs from the step before's frame (for the
first step, from the last step's): what a frame change writes, a run's
address once and its patterns one after another. The runs of all the tiles
are what is written when the tiles may hold anything: at the start, when the
game launches an animation that wasn't on its last step, or when some still
wait from a frame change before.

Frames and runs can sit anywhere in the table after the animations, and be
shared: steps that show the same frame point at the same one.

A **palette animation**:

| Size | Field |
|---|---|
| byte | `flags`: bit 0 `ONCE`, bit 1 `BY_GAME`, bit 2 `SHOWN` (the palette holds its first frame already), as a tile animation's; bits 3-7 0 |
| byte | `delay`: ticks, 0..255 |
| byte | `C`: the palette entries it drives, 1..16 |
| byte | `S`: the steps of its turn, 1..255 |
| byte | `R`: the runs of side-by-side entries they make, 1..C |
| 2 bytes × R | each run: its first entry in CRAM, 0..31 (0..15 the background palette's, 16..31 the sprites'), and its length; ascending, apart, all in one palette, the lengths adding up to C |
| 3 bytes × S | each step: its `duration` (byte) and its frame's offset (word), as a tile animation's |

A **frame** of a palette animation is C bytes, the colours (`%00BBGGRR`,
0..63) of its entries, run after run, each run's in order.

Editor validations - the ones `GSL_animInit` makes too:

* T ≤ 16, P ≤ 8;
* each tile animation drives 1 to 64 tiles, and all of them together no
  more than **64**; each palette animation drives 1 to 16 entries;
* a turn has 1 to 255 steps, and every duration is 1 to 255 ticks;
* flags only from the ones above.

And the ones only the editor can make: no tile driven by two animations, no
palette entry by two; a tile's place within the 512 tiles of VRAM.

## 4. The runtime (GSXAnim)

```c
#include "GSXAnim.h"

GSL_animInit(table, 0);                 /* the map's tiles loaded at VRAM tile 0 */
while (GSL_animVBlank(255)) ;           /* the display off: every first frame, now */
for (;;) {
  SMS_waitForVBlank();
  /* ... the game's own VBlank work: GSL_VBlank, the sprites ... */
  GSL_animVBlank(budget);               /* what the last GSL_animUpdate chose */
  /* ... the game's frame ... */
  GSL_animUpdate();                     /* a tick on: shown from the next VBlank */
}
```

Link `GSXAnim.lib` (from `GSXLib/src`'s Makefile). It needs nothing else of
GSXLib: a game without the map engine can animate a fixed screen.

* `GSL_animInit(table, firstTile)` takes a table and the VRAM tile the
  tileset's first tile is loaded at. Every animation shows its first frame:
  the ones without `SHOWN` are written by the first `GSL_animVBlank`s.
  Returns `GSL_ANIM_OK`, or what is wrong (`GSXAnim.h`), and then plays
  nothing. It doesn't touch the VDP.
* `GSL_animUpdate()` moves every running animation on by a tick, once a
  frame. Whatever it changes is written by the next `GSL_animVBlank`.
* `GSL_animVBlank(budget)` writes, in the VBlank, the colours of the palette
  animations whose frame changed, and tiles up to `budget`: each animation
  it writes takes its tiles and **one more** - N tiles of an animation take
  N + 1 of the budget, as an animation's own work (its place in the queue,
  its first run's address) takes about a tile's time. So a budget bounds the
  cycles (§5). Animations whose tiles changed wait in a queue, in the order
  they changed: one that doesn't fit in what is left of the budget waits for
  the next VBlank, whole, first in line, so it never shows half a frame -
  unless it is the first in line and alone takes more than the whole budget,
  when it is written over as many VBlanks as it takes, `budget - 1` tiles
  each. One that waits shows its frame late, never wrong: if its frame
  changes again before, all its tiles are written. Palette animations don't
  count against the budget: a frame change of theirs is never split, and a
  budget of 0 (or 1) writes the colours alone. Returns the tiles still
  waiting (0: everything is shown). It runs with interrupts disabled and
  puts them back as it found them.
* `GSL_animLaunch(number)` starts an animation - by its number, §3 - from
  the next tick, as from tick 0: one started by the game, or one running on
  its own, over. What changes is written by the next `GSL_animVBlank`: its
  first step's runs if it was on its last step (one made once and over, say),
  all its tiles otherwise.

The table must be mapped whenever `GSL_animUpdate`, `GSL_animVBlank` and
`GSL_animLaunch` run (patterns and colours are read from it then); a game
that keeps it in a bank it pages maps that bank first.

## 5. Costs

Measured on [examples/gsxlib_anim_test](../examples/gsxlib_anim_test/README.md),
in Z80 cycles:

* `GSL_animUpdate`: **39** a frame in which no step is due - whatever the
  animations, one or twenty: a single countdown runs to the soonest. When
  one is due: ~50, ~35 an animation and ~15 one counting, and ~630 a step;
  a tile animation's frame change lists its runs, ~770 and ~380 a run; a
  palette animation's, ~340. A lantern's flame changing 2 tiles side by
  side: ~1,900 that frame.
* `GSL_animVBlank` with nothing to write: ~45. With something: 240, and
  * tiles: 40, plus ~450 for each tile animation it writes, ~180 a run of
    tiles side by side and **526 a tile** (its 32 bytes, through `OUTI`);
  * colours: 80, plus ~240 for each palette animation it writes, ~95 a run
    of side-by-side entries and 21 a colour.

  The flame's 2 tiles: ~1,950 cycles that VBlank. Water cycling 3 colours
  side by side: ~720.
* **The budget's bound**: a unit of the budget - a tile, or an animation -
  takes 712 cycles at the most, a tile alone in its run (its address, its 32
  bytes and the run's bookkeeping); an animation's own work takes less. So
  the tiles a `GSL_animVBlank(budget)` writes take at most
  **290 + 712 x budget** cycles, its colours aside. Measured on the 27
  tables, no call came within 100 cycles of it; the heaviest a unit took
  was 678 (3 tiles in 3 runs: 2,992 cycles for 4 units), and a lantern's 2
  tiles side by side take 1,682 for 3. A game whose VBlank has C cycles left
  after its own writes can write the colours first (`GSL_animVBlank(0)`),
  then pass `(C - 290) / 712`, less what its own code takes between the two:
  5,000 cycles, a budget of 6. GSXLib's viewer does that, C from the V
  counter (`anim_budget()` in [viewer/main.c](viewer/main.c)).
* Code: 2,473 bytes. RAM: 920 bytes (its 24 animations, the runs waiting,
  the queues).

MasterTile's meter of the heaviest frame works these out from the same
figures.
