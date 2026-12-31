# GSXLib raster parallax — strip model and recommended export format

Raster parallax on the SMS means changing the **X scroll register per
scanline** with the VDP line interrupt, splitting the screen into horizontal
bands ("**strips**") that move at different speeds. It is a **game-side
technique**: GSXLib needs no changes and is compatible by design (the engine
touches the VDP only during VBlank, where line interrupts don't fire, and
rewrites the base scroll every frame — the strips simply override it line by
line during active display).

Everything needed is already in SMSlib:

| API | Role |
|---|---|
| `SMS_setLineInterruptHandler(fn)` | the per-boundary callback |
| `SMS_setLineCounter(n)` | programs the scanline interval (VDP reg 10) |
| `SMS_enableLineInterrupt()` | enables the line IRQ |
| `INLINE_SMS_setBGScrollX(v)` | fast scroll write, made for IRQ handlers |

The working reference implementation is the **`examples/gsxlib_parallax`**
example (three strips: far 1/4, near 1/2, playfield 1:1).

GSXLib also ships it as a runtime: **GSXStrips** (`GSXStrips.lib`, see
section 7) runs the strips of a section 5 strip table - the one an editor
exports - with the line interrupt, the counter schedule and the
synchronization rule of section 4 done for you. Its strips can also have
**colours of their own** - water, a cave, a sky at dusk - and the game can move
them up and down the screen while it runs.

---

## 1. The strip model

The screen is divided top-to-bottom into N strips. Each strip has an X scroll
value **recomputed once per frame** by the game, following one of these
modes:

| Mode | Value per frame | Typical use |
|---|---|---|
| **relative** | `cameraX × factor` (signed 8.8 fixed point) | layers tied to the world: `0x0100` = the playfield, `0x0080` = half speed, `0x0040` = quarter, `0x0000` = static (HUD), negative = opposite direction |
| **autonomous** | accumulator `+= velocity` (signed 8.8 px/frame) | self-moving layers (drifting clouds) |
| **autonomous over the stage** | `cameraX + accumulator` (the accumulator as above) | layers moving on their own *in the world*: clouds the camera also carries past |

Fixed point is not optional: fractional speeds without a sub-pixel
accumulator (or a power-of-two shift of the camera, as the example does)
look jerky.

Exactly **one strip is the playfield**: the band whose content GSXLib
scrolls and updates. All other strips display whatever map rows fall inside
them, shifted by their own offset — which leads to the golden rule below.

## 2. Hardware constraints

* **X only.** The VDP samples the X scroll (reg 8) every scanline, but the
  Y scroll (reg 9) is latched once per frame: strips cannot move vertically
  relative to each other. This is the machine, not the library.
* **Latency** (measured on a Master System 2 and in Emulicious with
  `examples/gsxlib_line_timing`): a scroll written within **~224 cycles**
  of the Z80 starting to take a line interrupt shows from the **next**
  line; written from ~227 to ~447 cycles in, from the line after that. The
  instruction the interrupt lands on delays it by up to ~23 cycles. SMSlib's
  ISR reaches a C handler ~300 cycles in - two lines; GSXStrips' handlers
  write 61 cycles in - the next line.
* **Colours** (measured on a Master System 2 with
  `examples/gsxlib_line_colors`, which has the whole story): while the VDP
  draws a line it takes few of the CPU's writes to the palette, and what it
  takes shows from there on. Between a line and the next it takes them three
  times, so **three colours change with no trace on the screen, of consecutive
  palette entries**: written 16 cycles apart (three `OUTI`), the first 200 to
  209 cycles after the interrupt of the line before comes. That is so tight
  that the CPU has to be asleep, waiting for that interrupt (`HALT`). Two,
  written 24 apart, have three times the room, and an interrupt taken as it
  comes makes it. A fourth never fits: more colours take the lines below, three
  each. Don't go by Emulicious here: it shows as clean some that the console
  doesn't.
* **Count**: each boundary costs one IRQ. GSXStrips runs up to 128 a frame:
  version 1 tables cap the export at **8 tile-row strips**, version 2 ones
  at 16 strips starting on any line, and per-line strips (section 6).
* Boundaries can be any scanline, but **8px (tile row) alignment** is
  recommended so content seams coincide with tile edges.

## 3. The golden rule: strip content must be periodic

The strips share the engine's single 32-column nametable, and GSXLib's
column updates write map content **aligned to the playfield scroll**. A
strip displayed at a different offset reads columns across the engine's
seam — garbage there, *unless the strip's rows are horizontally periodic
with a period that divides 32 tiles* (1, 2, 4, 8, 16 or 32), which makes
every column's content independent of alignment.

* Period 1 (uniform rows) is seamless but **motion is invisible** — fine
  for flat skies or HUD backgrounds only.
* The example uses period 8 tiles (2 alternating MT4 metatiles).
* This is the key **editor validation**: when the user marks map rows as a
  non-playfield strip, verify their content repeats with a valid period and
  warn otherwise ("this strip will show seams").
* A strip that moves as the playfield does (mode 0, speed `0x0100`) is the
  playfield too: any content will do. That is what a zone with colours of its
  own is, a flooded floor say.

One related engine fact becomes visible with parallax: **at the absolute
right limit of the map** (`camera X == map width - 256`), the engine's
incoming-column update reads one metatile column *past* the map width,
which wraps (row-major) to the **next map row's first column**. In plain
GSLib/GSXLib this is harmless — that column lands beyond the playfield's
visible edge — but a slower strip displays it. Keep the camera **8 px short
of the right edge** when parallax is active (as the reference example does),
or pad the map with one extra strip-safe column.

## 4. Runtime contract (what the game/runtime does)

**The synchronization rule** (the #1 pitfall): the strip values the line
handler applies during a frame must be derived from the camera position
**the engine just committed to VRAM** — i.e. compute them **inside VBlank,
after `GSL_VBlank()`**, and nowhere else. Computing them after
`GSL_scroll()` (during active display) hands the handler *next* frame's
scroll for *this* frame's nametable: a one-frame skew that exposes the
engine's incoming column as a stale-content stripe at the left edge when
scrolling left, as wide as the scroll speed. (It looks fine scrolling
right only because the engine writes the right-incoming column one frame
before any of its pixels become visible — the skew exactly consumes that
margin; the left side has none.)

In VBlank, **after** `GSL_VBlank()` (which writes the playfield scroll):

```c
x = GSL_getCurrentX();                     /* the position now in VRAM   */
stripScroll[0] = (unsigned char)(0 - (x >> 2));
/* ...one value per strip... */
```

```c
INLINE_SMS_setBGScrollX(stripScroll[0]);   /* top strip owns line 0      */
stripIdx = 0;
SMS_setLineCounter(firstBoundary - 2);     /* see counter mechanics below */
while (SMS_getVCount() >= 32) ;            /* wait for scanline 0...      */
SMS_setLineCounter(intervalLines - 1);     /* ...then set the chain value */
```

In the line handler:

```c
void lineHandler (void) {
  if (stripIdx >= STRIP_COUNT - 1) return; /* ignore trailing underflows */
  ++stripIdx;
  INLINE_SMS_setBGScrollX(stripScroll[stripIdx]);
}
```

**Counter mechanics** (empirically verified on Emulicious): a boundary
becomes *effective* about **two lines after** the counter underflow — the
IRQ is raised at the underflow, but the ISR dispatch plus handler latency
land the scroll write past the next line's latch point. (That is SMSlib's
ISR and a C handler. The latch comes ~224 cycles after the interrupt: a
handler that writes sooner makes it the next line - GSXStrips' do.) And VDP reg 10 is
copied into the counter on **every line outside the active area** and at
**every underflow** — so the value present at an underflow sets the *next*
interval, not the current one. Consequences:

* the value armed during VBlank controls the **first** underflow line:
  program `firstBoundary - 2`;
* the chain intervals come from reg 10's value *at* each underflow:
  program `interval - 1` **after the active display has started** (the
  `SMS_getVCount()` wait above; the `>= 32` comparison works on both NTSC
  and PAL V-counter sequences) — and with unequal strips, keep programming
  it **one boundary ahead** from the handler.

**Vertical scroll**: in this spec (v1) parallax implies a vertically locked
window — strips are anchored to the screen. (The advanced variant —
boundaries defined in map rows and reconverted to scanlines from the camera
Y each frame — is possible but out of scope here.)

## 5. Recommended export format (editor)

A small blob, designed to live next to the scrolltable export:

| Offset | Size | Field |
|---|---|---|
| 0 | byte | strip count N (1..8) |
| 1 + i×4 | byte | `start_row` — first tile row (8px units) of strip *i*; entry 0 must be 0; strictly ascending, below 24 |
| | byte | `mode`: 0 = relative to camera, 1 = autonomous, 2 = autonomous over the stage |
| | word | `speed`, signed 8.8 little-endian (factor for mode 0, px/frame for modes 1 and 2; positive moves the content left) |

A strip extends to the next strip's `start_row` (the last one to the bottom
of the screen). The playfield is the strip with mode 0 and speed `0x0100`;
a static HUD bar is mode 0, speed 0.

Editor validations: ascending unique boundaries, exactly one playfield
strip, ≤ 8 strips, and the periodicity check of §3 on every non-playfield
strip.

### Version 2

Strips on any line, and **per-line strips**: a gradient of speeds from a
strip's first line to its last, a wave - as tall all over, or **tapered**,
one height on the strip's first line and another on its last -, or both, a
value every line or every 2; and strips with **colours of their own**. A
version 2 table starts with `0xF2` (a version 1 table starts with its strip
count, 1..8, so the two can't be confused); the rest is strips of 4 to 11
bytes, and what their colours take:

| Offset | Size | Field |
|---|---|---|
| 0 | byte | `0xF2`: version 2 |
| 1 | byte | strip count N (1..16) |
| | byte | `line`: the strip's first scanline; entry 0 must be 0; strictly ascending, below 192 |
| | byte | `flags`: bits 0-1 the mode (as version 1); bit 2 `GRADIENT`; bit 3 `WAVE`; bit 4 `HALF` (a value every 2 lines); bit 5 `TAPER` (only with `WAVE`); bit 6 `COLORS`; bit 7 0 |
| | word | `speed`, signed 8.8 (as version 1) — with `GRADIENT`, the strip's first line's |
| | word | `GRADIENT`: `end_speed`, signed 8.8 — the strip's last line's, in the same mode; the lines between in proportion |
| | byte | `WAVE`: `amplitude`, px, 1..31 — with `TAPER`, the strip's first line's, 0..31 |
| | byte | `WAVE`: `wavelength`, lines a cycle, 2 or more |
| | word | `WAVE`: `crest_speed`, signed 8.8 lines a frame the crests move down (negative: up) |
| | byte | `TAPER`: `end_amplitude`, px, 0..31 — the strip's last line's; not 0 at both ends |
| | byte | `COLORS`: `lines`, 1..11 — how many lines of colours follow, 4 bytes each |
| | byte | — `entry`, 0..29: the first of three consecutive palette entries (0-15 the background's, 16-31 the sprites'); bit 7 (`TWO`), in a strip of one line that isn't the top one: only the first two change |
| | 3 bytes | — their colours, as the palette takes them (`00BBGGRR`) |

A strip with `GRADIENT` or `WAVE` takes a value every line (every 2 with
`HALF`): its line's position - the first line's and the last line's in
proportion, both exact - and, with `WAVE`, plus `amplitude` × sin(2π (line
− crest_speed × frames) / wavelength) px, the line counted from the strip's
first; with `TAPER`, a line's `amplitude` is its own, the first line's and
the last's in proportion, both exact: water that doesn't stir at the shore
and sways in full at the bottom of the screen is one strip, 0 to 2 px. Each
mode applies throughout: a gradient of camera factors (layers
that drift apart as the camera moves), of speeds of their own (flow), or of
speeds over the stage; `end_speed` 0x0100 in mode 0, or 0 in mode 2, ends the
strip moving as the stage (the playfield) does.

A strip with `COLORS` changes those colours, the background's or the sprites',
on its first line, and they stay till another strip changes them, or the
bottom of the screen. Three change there; with more `lines`, three more on
each line below, a stair: put first the ones that show most. Only the entries
that the strip shows otherwise than the one above it need writing; an entry
that fills a line of three without changing is written with the colour it has.
**The top strip's** are what every VBlank puts back at the top of the screen:
it must have every entry the others change, with the colour the top of the
screen shows, or from the second frame on it would have what the last strip
left (`GSL_stripsInit` checks that it has colours, not which). With `TWO`, the
third colour is still in the table and has to be the one that is there already:
a cut of two colours costs less (section 7), but where it can't be made that
way the runtime makes it as one of three. (These are the Master System's
colours, a byte each: a Game Gear's take two.)

Editor validations, beyond version 1's: ≤ 16 strips; ≤ 128 line
interrupts — one for each line the scroll changes on below line 0: a
strip's first, and each of a per-line strip's values; ≤ 8 gradients and
≤ 2 waves, tapered or not; the colours, and what the waves take of the
**512 bytes** of RAM they share.

The colours:

* if a strip has them, the top one has them too, with every entry of the rest;
* no strip that starts on lines 1 to 3 has them;
* a strip's lines of colours end before the next strip that has them starts,
  and before the bottom of the screen: `line + lines` ≤ its `line`, or 192;
* in all they take no more than **240 bytes** of RAM: 1, and 4 for each line of
  the top strip's; then, down the screen, 1 and 5 for each line of the others.
  One that starts right after the last line of colours of the one before it, or
  a line later, goes on with it: it saves its 1, but that line between, if there
  is one, takes 5 as well. `strip_table()` in `viewer/patch_rom.py` is the
  reference.

The waves:

* a wave that isn't tapered, 256;
* a tapered one, 69 + its values (lines, or lines / 2 with `HALF`) + twice
  the px each value reaches, and no more than 127 values. The px a value
  reaches is its height, rounded — as the runtime works it out, integer for
  integer: `taper_room()` in `viewer/patch_rom.py` is the reference;
* a tapered one of a single value, none: there is no wave there.

So the most values a tapered wave can have, by itself and beside a plain one:

| Heights, px | 0-1 | 0-2 | 0-3 | 0-4 | 0-6 | 0-8 | 0-12 | 0-16 | 0-31 | 2-4 | 4-8 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| by itself | 127 | 127 | 113 | 89 | 63 | 49 | 34 | 26 | 13 | 63 | 33 |
| beside a plain wave | 99 | 63 | 47 | 37 | 26 | 20 | 14 | 11 | 5 | 26 | 14 |

## 6. Per-line effects (the strip model's limit case)

Fine-grained strips down to a couple of scanlines: the handler walks a
table of reg-8 values, one underflow at a time:

```c
volatile unsigned char lineIdx;
unsigned char lineScroll[LAST_INDEX + 1];   /* one value per line + the steady band */

void lineHandler (void)
{
  if (lineIdx > LAST_INDEX) return;         /* one trailing underflow fires */
  INLINE_SMS_setBGScrollX(lineScroll[lineIdx]);
  ++lineIdx;
  if (lineIdx > LAST_INDEX) SMS_setLineCounter(255);
}
```

Mechanics (all consequences of the rules in §4, plus two empirically
verified facts of their own):

* **minimum granularity from C is 2 scanlines** (reg 10 = 1): the SMSlib
  ISR dispatch plus a C handler costs ~300 cycles, more than one 228-cycle
  scanline — armed with reg 10 = 0 the chain falls behind ~1 line per
  interrupt and the effect smears to twice its height. True single-line
  effects need an escape from the handler model. The reference escape is
  the **HALT method** (`examples/gsxlib_layers_1px`): a custom crt0 points
  the IRQ vector at a minimal asm ISR (acknowledge and return, ~85
  cycles), reg 10 = 0 fires one IRQ per scanline *only while the band
  runs*, and the band code sits in `ei : halt` — since HALT is the only
  instruction running when each IRQ arrives, acceptance latency is
  constant and every write lands on the same spot of every line: **zero
  jitter**, ~7% of the frame of real work for 32 lines, and the CPU
  sleeps while it waits. The alternative, when the toolchain must stay
  stock, is **racing the beam**: no interrupts, a cycle-counted asm loop
  entered at scanline 0 writing one value per 228-cycle iteration — but
  the sync is a V-counter busy-poll (±25-cycle frame-to-frame phase, and
  a VBlank overrun skips the whole band for a frame) and the padding
  spins the CPU the band would otherwise sleep;
* armed with reg 10 = 1 during VBlank, the chain underflows on lines
  1, 3, 5...; by the *k+2 rule* the handler's walk starts at **index 1**
  and the VBlank-written `lineScroll[0]` covers the first lines (strip
  boundaries land within ±1 line — irrelevant for gradients and waves);
* the last table entry is the steady band below the effect (the playfield
  value); after writing it, the handler sets **reg 10 = 255** to silence
  the rest of the frame (≈25% CPU of pointless interrupts otherwise) —
  the immediately following underflow still fires once, hence the guard —
  and VBlank re-arms for the next frame;
* cost: ~300 cycles per 2-line strip (a 32-line effect band ≈ 8% of the
  frame);
* the **synchronization rule** (§4) applies unchanged: rebuild the whole
  table inside VBlank, after `GSL_VBlank()`;
* the **golden rule** (§3) applies per strip line: every tile row touched
  by the effect must be horizontally periodic.

**The shear principle** (what to feed the table): a *persistent* per-line
speed gradient (line speeds as factors of the camera position) makes line
positions diverge **without bound** as the camera travels — the offset
between adjacent lines grows with x, and the band degenerates into
rotating diagonals. That is correct behavior, not a bug; racing-game
"perspective floors" only look right because their art is drawn for that
shear. Note also that small factor spreads make the speed differences
themselves *imperceptible* — the eye only sees the accumulated shear and
its quantization jumps. Three patterns that do work over normal tiles:

* **bounded phase**: a sine of the line index plus a per-frame phase
  (amplitude a few px) — the classic SMS **water/heat wobble**, zero
  divergence;
* **autonomous flow**: each line drifts at its own constant px/frame speed
  on top of the camera, integrated with 8.8 fixed-point accumulators —
  the speed gradient becomes *visible* (even when idle) and the motion is
  perfectly smooth; divergence still wraps mod 256, which over periodic
  content reads as flowing layers;
* **elastic** (motion-coupled): per-line *lags* that grow with the camera
  motion at graduated rates, are clamped to graduated caps, and always
  ease back toward zero (`lag -= lag >> 4`) — the band leans into the
  movement with visible per-line speed differences and straightens up
  when idle. This is the bounded answer to "lines that move when you move
  and stop when you stop": an uncapped camera-factor gradient does that
  too, but freezes *displaced*, accumulating shear forever;
* **layered parallax** (camera-relative): the §1 strip model taken to
  2-scanline strips — strip *i* at factor *(i+1)/N* of the camera, frozen
  when idle, the last factor = 1 blending into the playfield. Two rules
  make it work where a naive gradient fails: spread the factors **wide**
  (adjacent layers must differ enough for their relative speed to be
  visible — think 1/16 steps, not 1/100) and compute each strip's offset
  as an **exact product** (`(x*(i+1)) >> 4`, incrementally), never from a
  shared quantized step. The layers drift apart proportionally to x —
  over content drawn as horizontal layers (skies, clouds, water) that
  reads as depth, which is the point.

Reference example: `examples/gsxlib_linescroll` — 15 two-line strips over
the playfield, one ROM per pattern built from a single source
(`-DLINE_MODE=N`): `gsxlib_wobble.sms`, `gsxlib_flow.sms`,
`gsxlib_elastic.sms` and `gsxlib_layers.sms`, each with a flat A/B
reference on button 2 (hold).

For the true 1-scanline limit, `examples/gsxlib_layers_1px` rebuilds the
layered-parallax pattern as 32 one-line strips with the zero-jitter HALT
method (custom crt0 + minimal ISR, one HALT-locked write per scanline).

**An interrupt every line, no help from the main loop.** Once the latch was
measured (`examples/gsxlib_line_timing`: a write within ~224 cycles of the
interrupt shows from the next line), a third way beat both: an interrupt on
every line with a handler short enough to leave the main loop half of it -
the IRQ vector dispatching through the shadow registers straight to it,
which writes the line's value 61 cycles in, 113 cycles in all. It stays on
the line with a game's main loop running (up to ~20 cycles of delay before
the interrupt is taken, 140 to spare), and costs half of what HALT or a
cycle-counted loop keep the CPU for: ~6% of the frame for 32 lines, against
~12.5%. GSXStrips (section 7) runs per-line strips from a version 2 table
that way: gradients, waves and tapered waves, a value every line or every 2.

## 7. The strips runtime (GSXStrips)

`GSXStrips.lib` (`src/GSXStrips.c`, `GSXStrips.h`) runs a section 5 strip
table as it comes from the editor, either version: tile-row strips, strips
on any line, and per-line strips - gradients, waves and tapered waves, a
value every line or every 2 - in modes 0, 1 and 2, with colours of their own or
without. It is a library, so only a game that calls it links it, and it knows
nothing of the scroll engine but the window's x, so it works over GSXLib's
maps (any metatile size) and over any other scroller that writes its columns
aligned to the playfield scroll.

```c
#include "GSXStrips.h"

GSL_stripsInit(strip_table, GSL_getCurrentX());   /* once, before the first VBlank */

for (;;) {
  /* ...the frame's logic, GSL_scroll(dx, 0)... */
  if (rising) GSL_stripsMove(WATER, 1, --level);  /* before the update, if any */
  GSL_stripsUpdate(GSL_getCurrentX());            /* once, after GSL_scroll */
  SMS_waitForVBlank();
  GSL_VBlank();
  GSL_stripsVBlank();                             /* straight after GSL_VBlank */
}
```

| Call | When | What |
|---|---|---|
| `GSL_stripsInit(table, x)` | once, the window placed | checks the table (returns `GSL_STRIPS_OK`, `_BAD_COUNT`, `_BAD_ROWS`, `_BAD_MODE`, `_BAD_WAVE`, `_TOO_MANY`, `_NO_ISR` or `_BAD_COLORS`), works out each strip's steps for window moves of -8..+8 px, the line counter's chain, and a program that fills a frame's values. A table whose scroll never changes below line 0 (the playfield alone) runs nothing. A plain wave takes it ~0.05 s, a tapered one ~0.13 s if it has 24 values and up to 0.45 s if it takes all the RAM there is |
| `GSL_stripsTableSize(table)` | anywhere | the bytes a table takes, either version: to copy one |
| `GSL_stripsUpdate(x)` | once a frame, after the frame's `GSL_scroll` | moves the strips on to the window's new x (and the drifting ones and the waves by a frame) into the table the next VBlank shows; a move over 8 px is a jump, the whole way from the x before (both 0..65535), so the strips at an x are the same however the window got there - init's first update is a jump from 0 |
| `GSL_stripsVBlank()` | every VBlank, right after `GSL_VBlank`, interrupts enabled - strips or not | hands that table to the line interrupt, writes the top strip's scroll and colours, starts the counter; with nothing to run, puts the dispatch back on `SMS_isr` |
| `GSL_stripsMove(strip, count, line)` | before the frame's `GSL_stripsUpdate`, on the frames a strip moves | strip `strip` (from 1: the top one stays) starts on `line`, and the next ones, `count` in all, go with it, the lines between them the same. Returns `GSL_STRIPS_OK`, or `GSL_STRIPS_BAD_MOVE` and nothing moves (see below) |
| `GSL_stripsSetColor(strip, entry, color)` | in the VBlank, before `GSL_stripsVBlank` | another colour for one of a strip's, from that frame on. Returns how many of its lines of colours have the entry: 0, none |
| `GSL_stripsPause()` | before any VDP access outside the VBlank (`GSL_refreshVDP`...); after aPLib or MBMlib | the line interrupt off until the next `GSL_stripsVBlank` - its register writes would send those writes elsewhere - and the dispatch back on `SMS_isr` |

**Link `crt0_strips.rel` in place of `crt0_sms.rel`.** Its IRQ vector
dispatches through the shadow registers - `ex af,af' : exx : jp (hl)`, HL'
holding the handler - so an interrupt reaches the strips' handler with a
whole set of registers of its own and nothing to save: the scroll is written
61 cycles in (96 the frame's first), and an interrupt costs 113 cycles, 217
where it sets the line counter's count, the frame's first 35 more. Every
other interrupt - the VBlank's, and any while no strip's line is due - goes
to `SMS_isr` untouched, ~70 cycles later than through `crt0_sms`.
`GSL_stripsInit` returns `GSL_STRIPS_NO_ISR` if the crt0 isn't there.
**Nothing else may use the shadow registers** (`exx`, `ex af,af'`) with
interrupts enabled: every interrupt jumps to HL', strips or not. GSXLib's
`GSL_VBlank` works with them, in the VBlank, and puts them back as they were;
`GSL_stripsVBlank` sets them up for the frame's chain, or, with nothing to
run, puts the dispatch back on `SMS_isr` - call it every VBlank, strips or
not, right after `GSL_VBlank`. SMSlib's aPLib decompressor and MBMlib use
them and don't put them back: run those with interrupts disabled, and call
`GSL_stripsPause()` after them, before interrupts come back on. GSLib's
`GSL_VBlank` (the original GSLib's) doesn't put them back either: with it,
`GSL_stripsVBlank` straight after is a must. SDCC's code, its runtime
library, SMSlib's other functions and PSGlib don't use them.

The synchronization rule of section 4 holds by construction: the update
fills a second table during the frame, from the x `GSL_VBlank` will put on
the screen, and `GSL_stripsVBlank` swaps it in. The chain: a line interrupt
the line before each line the scroll changes on (a strip's first, each of a
per-line strip's values), each writing its value 61 cycles in - the next
line, measured. The VBlank's count runs out twice to start the chain, on R
and 2R + 1 (the most R that fits before the first change; dummies that write
the scroll already showing); each interrupt sets the count the run-out after
next reloads with - only where it changes, so a run of lines is all short
interrupts - and the last two set 255. A strip can start on any line from 1
on.

**A frame that takes too long** - the main loop isn't back at
`SMS_waitForVBlank` when the VBlank comes - shows the last one again, with its
strips and their colours. (A main loop that waits some other way has that done
on every VBlank, before its own `GSL_stripsVBlank`: ~500 cycles more, and the
same on the screen.) So code that writes to the VDP for longer than a frame - a
screen loaded with the strips running - finds their interrupts in every one of
them, not in the first alone: call `GSL_stripsPause()` before it.

### Colours

(`examples/gsxlib_flood` has all of this and the next section at work: a stage
that floods.) A strip's colours change between the line above it and its
first, three of them, and three more for each line of colours it has, on the
lines below. The runtime does it on the cycles section 2 gives: for three, the
interrupt two lines above the strip puts the CPU to sleep till the next one,
which writes the scroll of the strip's first line and then the colours, and
holds the CPU while there are lines of them, with the scroll of each line
written on the way - waves go on through them. Two colours (`TWO`) take the
interrupt of the line above as it comes, with no sleeping, if it can be: the
strip is two lines tall at least and has no value on every line, and nothing
changes on the line above it.

What the game has to know:

* the entries the strips have are the strips': the VBlank writes the top one's
  every frame, and the others theirs on the way down. `SMS_setBGPaletteColor`
  on one of them lasts till the next line that writes it: use
  `GSL_stripsSetColor`, once for each strip that has the entry (one that
  doesn't shows what the strip above it left). All the other entries are the
  game's, as always;
* GSXAnim's palette animations write to the palette, not to the strips: keep
  them off the entries the strips have;
* the sprites' colours change on that line of the screen, whatever sprite is
  there: one that crosses it has some lines of each - a hero with the water to
  the waist.

### Moving strips

`GSL_stripsMove` takes strips up and down while the game runs: water that
rises, a curtain that falls. What moves is the line where the strip starts, not
the picture: the map stays, and the rows the strip leaves or takes are scrolled
and coloured as the strip they are in now. Some at once - foam, and the water
under it - are one call with `count`, and separate ones a call each; all of
them before the frame's `GSL_stripsUpdate`. It refuses, and moves nothing, if a
strip would be where it can't:

* they stay below the first line of the strip above them and above that of the
  one after them, and none starts below line 191;
* a strip with colours starts on line 4 or below;
* after a strip with `n` lines of colours on line `y`, the next starts on line
  `y + n + 1` or below, `y + n + 2` if it has colours too. One that starts
  nearer in the table - foam two lines tall, over water with colours - is one
  with it from then on: they only move together;
* the strip above them and the last of them get taller or shorter: neither has
  a gradient or a tapered wave, whose values are worked out at init for a
  height. A plain wave, or a strip with one value, is fine;
* the line interrupts are still 128 at the most.

**What it costs a frame** (`examples/gsxlib_strips_test`, measured with
ONIKIRI's smsprof; the update's to within ~5%):

| | Line interrupts | `GSL_stripsUpdate`, moving |
|---|---|---|
| the table | 35, and one or two interrupts more that start the chain | ~830; ~1,250 with gradients or waves |
| a strip | 113 cycles (217 where the count changes) | ~80; ~45 with gradients or waves in the table |
| a gradient | 113 a value | ~1,280, and 61 a value |
| a wave | 113 a value | ~610, and 82 a value |
| a tapered wave | 113 a value | ~610, and 46 a value; while its crests move, ~140, 66 for each 128th of a turn they move in the frame, and 98 for each px a value moves |
| a strip's colours | three, ~430 more than the strip without them; 228 for each line of colours more, the scrolls of those lines with it. Two, ~190 | — (`GSL_stripsVBlank`, ~470 cycles, ~100 more for each line of the top strip's) |
| `GSL_stripsSetColor` | — | ~400 if the strip has one line of colours, ~100 more for each of the rest |
| `GSL_stripsMove` | — | ~5,000 with 2 strips, ~7,000 with 7; the first time, or when others move than the last time, up to ~10,000. The 16 there can be, ~18,000. Refused, ~400 to ~3,000 |
| a jump of the window | — | ~400 to ~750 cycles a strip (a factor of 0 or 1:1, next to none), up to ~9,000 a gradient (the longer the move, the more) |

So a version 1 table of 4 strips costs ~1,050 cycles of interrupts and ~1,200
of update a frame; 32 lines of a gradient at a value a line, ~4,300 and ~4,500
(15% of the frame together), and every 2 lines ~2,400 and ~3,500 (10%). A
flooded floor - the playfield, and 40 lines of it with three colours of their
own -, ~1,150 and ~950 (3.5%); with a wave on those lines, a value a line,
~5,700 and ~5,100 (18%), every 2 lines ~3,500 and ~3,400 (12%). With the
window still and nothing drifting, the update costs nothing once both tables
are filled. A jump is another matter: ~3,000 cycles for 4 strips, but up to
~80,000 with 16 strips and 8 gradients, more than a frame: the one on the
screen stays there a frame or two longer. Mind the frame a jump lands on: a
game that draws the screen afresh (GSL_refreshVDP) and turns it back on in the
same frame has that frame's logic and the jump to fit in what is left of it.

A **tapered wave** costs less than a plain one while its crests move at a
calm pace, as water's do: init works out, for 128 steps of a turn, which
values move a px from each step to the next, and a frame only walks the steps
its crests have moved. 24 lines of a gradient and a wave of 0 to 4 px, 12
lines a turn and an eighth of a line a frame: ~6,100 cycles of update (5,900
to 6,700, the gradient's ~4,000 among them) and ~3,400 of interrupts; a plain
wave of 4 px in its place, ~6,500 of update. Every line has its own height,
and its px are where a sine of that height would put them to within 2/3 of a
px (heights up to 4 px; to within 4/5 up to 8; 1 to 1.7 the taller ones,
where they move fastest). Its cost goes with its crests' speed, though: a
frame walks crest_speed / wavelength of a turn - round the shorter way, half
a turn at the most -, and a whole turn is 66 × 128 + 98 × 4 × the sum of the
px its values reach. The tallest ones that fit, at a third of a turn a frame
or more - so fast that no wave is seen -, take ~25,000 to ~33,000.

Still yours: the window stays vertically locked (section 4); keep it 8 px
short of the map's right edge (section 3); and the strips' rows must be
periodic (section 3), which an editor that exports the table checks.

**Sizes**: ~5 KB of code, all of it assembly, init too (none of SDCC's
runtime library), and ~3 KB of RAM: up to 128 interrupts' values, twice
(0.25 KB); what the interrupts are and the counts they set, twice (0.4 KB);
the colours (0.25 KB); each strip's and each gradient's steps for each move of
the window, for 16 strips and 8 gradients (1.2 KB); the waves' (0.5 KB): 256 px
a plain one, what section 5 says a tapered one.
