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

---

## 1. The strip model

The screen is divided top-to-bottom into N strips. Each strip has an X scroll
value **recomputed once per frame** by the game, following one of these
modes:

| Mode | Value per frame | Typical use |
|---|---|---|
| **relative** | `cameraX × factor` (signed 8.8 fixed point) | layers tied to the world: `0x0100` = the playfield, `0x0080` = half speed, `0x0040` = quarter, `0x0000` = static (HUD), negative = opposite direction |
| **autonomous** | accumulator `+= velocity` (signed 8.8 px/frame) | self-moving layers (drifting clouds) |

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
* **Latency/jitter**: the ISR takes ~100 cycles (≈ half a scanline) before
  the handler runs, plus the jitter of the interrupted instruction. Fire one
  line early and keep strip boundaries on visually quiet edges.
* **Count**: each boundary costs one IRQ (~150 cycles total). Up to ~16
  strips is still negligible CPU; keep boundaries at least 2 scanlines
  apart. This spec caps the export at **8 strips** — plenty in practice.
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
land the scroll write past the next line's latch point. And VDP reg 10 is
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
| 1 + i×4 | byte | `start_row` — first tile row (8px units) of strip *i*; entry 0 must be 0; strictly ascending |
| | byte | `mode`: 0 = relative to camera, 1 = autonomous |
| | word | `speed`, signed 8.8 little-endian (factor for mode 0, px/frame for mode 1) |

A strip extends to the next strip's `start_row` (the last one to the bottom
of the screen). The playfield is the strip with mode 0 and speed `0x0100`;
a static HUD bar is mode 0, speed 0.

Editor validations: ascending unique boundaries, exactly one playfield
strip, ≤ 8 strips, and the periodicity check of §3 on every non-playfield
strip.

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
