# gsxlib_lake_split_1px

Two 1-scanline water bands on one screen, sharing a playfield between them:

| Scanlines | Strip | Effect |
|---|---|---|
| 0-31 | top band | **lake** ([gsxlib_lake_1px](../gsxlib_lake_1px/README.md)): background depth gradient (line *i* at *(i+1)/32* of the camera) + water wobble — a surface receding into the scene |
| 32-159 | playfield | the GSXLib-scrolled map at 1:1 |
| 160-191 | bottom band | **lake foreground** ([gsxlib_lake_foreground_1px](../gsxlib_lake_foreground_1px/README.md), *mirrored for a bottom placement*): line *i* at *(32+i)/32* — exactly 1:1 at line 160 (blending into the playfield above) accelerating to ~2× at line 191 (the nearest water, at the viewer's feet) + the same water wobble |

Both bands use the same 4px wobble at the same phase, so the two water sheets ripple in lock-step; only their depth gradients differ. Together they read as a coherent scene: **far water up top → shore/playfield in the middle → near water at your feet below**, each band easing to 1:1 exactly where it meets the central playfield. (The standalone [gsxlib_lake_foreground_1px](../gsxlib_lake_foreground_1px/README.md) is fast at *its* top because its band sits at the top of the screen; here the foreground band is at the bottom, so its gradient is vertically mirrored to stay fastest at the screen edge and 1:1 at the playfield seam.) The zero-jitter HALT machinery and `crt0_raster.s` are shared unchanged with the other 1px examples.

## Two independent bands, one proven mechanism

Each band is a **separate run of the exact HALT machinery of [gsxlib_lake_1px](../gsxlib_lake_1px/README.md)** — enable the line IRQ, HALT-lock 32 one-pixel scroll writes, disable the line IRQ — nothing about that proven path is changed. The top band self-syncs to scanline 0 from vblank as always. Between the bands the line IRQ is off and the game work (input, `GSL_scroll`, rebuilding both tables) runs on the free-running playfield lines. To reach the bottom band the code re-enables the line IRQ and its first HALT locks to line 160 the same way the top band's locks to line 0.

**Synchronization** (the [PARALLAX.md](../../GSXLib/PARALLAX.md) rule) holds for both: they are built from the camera position `GSL_VBlank` just committed, so both ends and the playfield agree. The top table is built one frame ahead (as in every 1px example); the bottom table is built the same frame, right after the commit and before the scroll.

**Reaching the bottom band by sleeping, not spinning.** With reg 10 = 0 the line IRQ fires every scanline, so one `HALT` == one line. After the game work the code counts exactly `BOTTOM_SYNC_LINE - VCount` HALTs to arrive at line 159 with the CPU **asleep between lines** — each of the ~110 playfield lines then costs only a bare ISR (~80 cycles) instead of a full 228-cycle busy-spin.

Critically this **keeps reg 10 = 0 for the whole frame**. It is tempting to skip the middle in a *single* long sleep (arm reg 10 to a big value, HALT once), but that does not work: during active display the VDP reloads the line counter only on underflow, so after the long sleep the counter is stuck at the armed value and the very next per-line HALT oversleeps by that amount — the bottom band then lands on a different scanline every frame (violent full-screen shaking). Two earlier attempts to be clever with reg 10 mid-frame both produced exactly that; the per-line HALT-count, which never touches reg 10, is the robust floor for this design.

`BOTTOM_SYNC_LINE` is the one timing knob: the scanline whose start pre-latches the bottom band's first value. Nudge it if the bottom band doesn't sit exactly at scanline 160 on your emulator/hardware.

Controls: Left/Right scroll, button 1 = 8px/frame turbo, **hold button 2 = flat A/B reference** (both bands flat).

Assets and map are shared with the [gsxlib_parallax](../gsxlib_parallax/README.md) example.

## Building

```
make            (or mingw32-make on Windows)
```
