# gsxlib_layers_1px

**True 1-scanline raster parallax with ZERO jitter** — `gsxlib_layers`, but each layer is a single pixel tall, using the classic **HALT** technique.

## Why this needs more than the other raster examples

The [gsxlib_linescroll](../gsxlib_linescroll/README.md) effects run their per-strip scroll writes from a line-interrupt handler written in C. That tops out at **2-scanline** strips for two reasons (both in [PARALLAX.md §6](../../GSXLib/PARALLAX.md)):

* the SMSlib ISR dispatch (~300 cycles) is longer than one scanline (228), so an every-line chain falls behind and smears;
* interrupt-acceptance latency varies 0..~23 cycles depending on which instruction the CPU was running when the IRQ arrived — that jitters the write point line to line.

## The HALT method

This example reaches a stable 1-pixel gradient by removing both problems:

1. **A custom crt0** (`crt0_raster.s`, a copy of the devkit one with the IRQ vector at `0x38` pointing to our own ISR) replaces SMSlib's interrupt handler.
2. **The line ISR does the strict minimum** — acknowledge the interrupt and `reti`. It does *not* write the scroll.
3. **During the band the main code sits in `ei : halt`.** Because `HALT` is the only instruction running when the interrupt arrives, acceptance latency is *constant*, so the `OUT` right after each `HALT` lands at the exact same point on every scanline. **Zero jitter.**

Sync needs no busy-wait: with `reg10 = 0` the line counter is reloaded (not decremented) on vblank lines 193-261, so it raises **no line IRQ there** — the line IRQ is enabled in vblank and the first `HALT` lands cleanly on scanline 0. The VDP latches the horizontal scroll at the *start* of each line, so a line's value must be written during the *previous* line: scanline 0's value is pre-written while still in vblank (it persists until line 0 latches it), then each `HALT` writes the next line's value. That pre-write is what gives the very first 1px strip its effect instead of inheriting the playfield scroll.

The line IRQ is **enabled only around the band** (`SMS_enableLineInterrupt` before, `SMS_disableLineInterrupt` after): lines 32-191 then cost a single `HALT` waiting for the frame IRQ, not ~230 wasted line IRQs per frame. (An earlier version left it on all frame and busy-waited on `SMS_getVCount` for the sync — that wasted most of the CPU and, worse, dropped the whole band on frames where `GSL_VBlank` ran long, flashing the flat background.)

Because our ISR replaces SMSlib's, the example reads the controller and tracks vblank itself (in the frame branch of the ISR), instead of `SMS_getKeysStatus` / SMSlib's vblank flag. GSXLib is unaffected (it is pure polling: `GSL_VBlank` is called by hand).

## Cost and limitations

* The CPU is **dedicated to the band while it runs** (here 32 scanlines ≈ 12% of the frame): it is parked in `HALT` or doing the writes. Outside the band the cost is just `GSL_VBlank` + building the table; the rest of the frame is a single `HALT`. A real game would run its logic on the active lines below the band.
* Timing is **NTSC-tuned** (the 1-line latch offset; the vblank line-counter behaviour). PAL works with adjusted constants.
* This is the maximum-stability approach; the trade is the dedicated CPU. The interrupt-driven 2px effects cost far less CPU but cannot reach a clean 1px.

Controls: Left/Right scroll, button 1 = 8px/frame turbo, **hold button 2 = flat A/B reference**.

Assets and map are shared with the [gsxlib_parallax](../gsxlib_parallax/README.md) example. For the mirror effect — a *foreground* band faster than the playfield, decelerating to 1:1 — see [gsxlib_foreground_1px](../gsxlib_foreground_1px/README.md), which shares this example's crt0 and ISR.

## Building

```
make            (or mingw32-make on Windows)
```
