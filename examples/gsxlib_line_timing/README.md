# gsxlib_line_timing

**A measuring ROM: where does a scroll write from a line interrupt land?** Per-line strips (bands thinner than a tile row, down to one scanline) need a register 8 write on every line, each landing on the line it is meant for. That depends on one number nobody had measured: the cycle, counted from the moment the Z80 takes a line interrupt, at which the VDP latches the next line's horizontal scroll. This ROM finds it, on an emulator or a console, and tries three ways of writing every line against it.

What was known before: [gsxlib_layers_1px](../gsxlib_layers_1px/README.md)'s HALT method writes ~120 cycles after the interrupt and lands on the **next** line; [GSXStrips](../../GSXLib/PARALLAX.md) (and `gsxlib_parallax`'s handler, where it was measured) writes 301 cycles after it and lands on the line **after next**. So the latch is somewhere between 120 and 301 cycles in — a 180-cycle uncertainty, most of a line.

## The screen

```
 LINE TIMING TEST          NTSC
 MODE HALT         LOAD BUSY
 PHASE 111 CYCLES IN
 FRAME 38.4%  32 LINES 12.3%
 WRITTEN FOR THE NEXT LINE:
 ||||||||||||||||||||||||||||||      <- band 1, lines 40-79
 /\/\/\/\/\/\/\/\/\/\/\/\/\/\/\      <- reference: no scroll
 WRITTEN FOR THE LINE AFTER:
 ||||||||||||||||||||||||||||||      <- band 2, lines 96-135
 /\/\/\/\/\/\/\/\/\/\/\/\/\/\/\      <- reference
```

Both bands are vertical bars **drawn shifted by a different amount on every line** (the reference rows show them as drawn: jagged). A run of interrupts from line 38 to line 135 writes one scroll value a line, each value shifting its line's bars back into place — but only on the line it was written for. Band 1's values are written for the line after the interrupt's (+1), band 2's for the line after that (+2). So, at a given phase:

* **band 1 straight** — the write lands on the next line;
* **band 2 straight** — it lands on the line after next;
* **both jagged, or shimmering** — it lands on neither steadily: the phase is on (or near) the latch, or two lines past it.

## The three methods

| Mode | How | CPU, per 32 lines of band | Phase range |
|---|---|---|---|
| **HALT** | the interrupt the line before the run sleeps through the run's interrupts in `ei : halt` and writes after each — the reference method of the `*_1px` examples, taken into the interrupt so the main loop is never asked to help | 12.3% (kept for the run) | 111-191 |
| **CYCLES** | the run's interrupt writes every line itself, cycle-counted, exactly 228 cycles (one line) apart | 12.6% (kept for the run) | 63-511 |
| **LINE IRQ** | an interrupt on every line (register 10 = 0), each writing its own line's value, as short as it can be: 116 cycles at phase 63 | 6.4% at phase 63, 11.5% at 159 | 63-159 |

HALT stops at 191: past it the loop would not be back in `HALT` before the next line's interrupt. LINE IRQ stops at 159, where the interrupt takes 212 of the line's 228 cycles.

The phase is counted the way GSXStrips counts its 301: cycles from the start of the interrupt's acceptance to the end of the `OUT` that writes register 8.

**LOAD** sets what the main loop does meanwhile. **BUSY** keeps it on long instructions (an interrupt waits up to 22 cycles for one to end, as in a game) and counts how much of it the method leaves — the **COST** line, as a share of the whole frame and per 32 lines of band. **HALT** keeps it asleep, so every interrupt is taken 0-3 cycles after it comes: the precise setting, for finding the latch.

The interrupt vector dispatches through the shadow registers (`ex af,af' : exx : jp (hl)`, HL' holding the handler), which nothing else in the ROM uses: that is what lets LINE IRQ write 63 cycles in. Every frame's chain is armed from the VBlank interrupt itself (SMSlib's frame hook), so a slow main loop can't skip one; each run turns the line interrupt off as it ends, and the next VBlank turns it on.

Controls: **button 1** mode (HALT, CYCLES, LINE IRQ, OFF), **button 2** load, **Left/Right** phase −4/+4, **Down/Up** phase −32/+32.

## How to measure

1. Start it and wait for the COST line (it measures a baseline first). It starts in HALT at phase 111: band 1 should be straight. Hold Right to 191 and watch band 1 stay straight.
2. Button 1: CYCLES, at phase 303 (GSXStrips' write): band 2 should be straight. Button 2 for **LOAD HALT**, then Down/Left until band 1 takes over: **note the first phase where band 2 is straight** — that is the latch. Then Up until band 2 breaks: it should be about 228 more.
3. The same with **LOAD BUSY**: the straight ranges narrow by the main loop's jitter — note them.
4. Button 1: LINE IRQ, phase 63: band 1 should be straight. Sweep it to 159 with both loads.
5. Note the COST line of each mode with LOAD BUSY.

Write down the console (SMS 1 or 2, Mega Drive with an adapter...) and the region the ROM shows: the VDP's timing is not the same on all of them.

## Results

Measured 2026-11-08 on Emulicious and on a Master System 2, both NTSC — **the two agree to the phase**:

| Test | Band 1 (+1) straight | In between | Band 2 (+2) straight | Then |
|---|---|---|---|---|
| CYCLES, LOAD HALT | up to 219 | 223 | 227-447 | — |
| CYCLES, LOAD BUSY | up to 203 | 207-223 shimmer | 227-431 | 435-451 shimmer, both jagged from 455 |
| HALT, both loads | the whole range, 111-191 | | | |
| LINE IRQ, both loads | the whole range, 63-159 | | | |

Costs per 32 lines (LOAD BUSY): HALT 12.3%, CYCLES 12.5% (phase 227) to 12.6% (445), LINE IRQ 6.4% (63) to 11.5% (159).

So **a write that ends within ~224 cycles of the interrupt's acceptance shows on the next line**; from ~227 to ~447 it shows on the one after, and every 228 cycles on, a line later. The line interrupt comes practically when the VDP latches the line's scroll: the CPU has almost the whole line to write the next line's value. A game's main loop delays the interrupt by up to ~20 cycles here (LOAD BUSY), which moves both edges down by as much.

LINE IRQ — half the cost of the other two — stays straight over its whole range under load: at its slowest phase (159, plus ~20 of delay) it is 45 cycles short of the edge, and at 63 about 140. It is the method for per-line strips.

## What an emulator model expects

ONIKIRI's `smsprof` runs this ROM headless and checks it: every phase above is measured, not just counted (each write lands exactly where the screen says, CYCLES' writes exactly 228 cycles apart). Its raster model puts the latch right on the interrupt — a write *t* cycles after line *L*'s interrupt shows from line *L* + *t* / 228 + 1 — which the console bears out to ~3 cycles: it sees the edge at 228, the console at ~224-226. LINE IRQ's costs are its figures with the 13 cycles each interrupt takes to be accepted, which its clock leaves out, added back; HALT's and CYCLES' are not, as their runs last as long as their lines whatever the acceptance takes.

## Building

```
make            (or mingw32-make on Windows)
```

It links SMSlib's locally compiled `src/SMSlib.lib` (which `build_all` builds): the distributed one predates SDCC's sdcccall(1) default, and the link stops on the clash.
