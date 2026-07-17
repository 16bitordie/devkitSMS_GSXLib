# gsxlib_foreground_1px

The mirror image of [gsxlib_layers_1px](../gsxlib_layers_1px/README.md): a **foreground** band at true 1-scanline granularity. There the line speeds *grow* from 1/32 of the camera up to 1:1 (a background easing into the playfield); here they *decrease* — the top line moves at **~2× the camera speed** and each line below is one step slower, easing down to exactly 1:1 at the band's last line, so it blends into the playfield with no seam. Line *i* scrolls at *(63-i)/32* of the camera.

Visually the band reads as something **nearer than the playfield** sweeping past overhead — tree canopy, cave ceiling, low clouds — the classic foreground strip of the 8/16-bit era.

## What it demonstrates

* **Scroll factors above 1× just work.** The X-scroll register is mod 256, so a strip may move as much faster than the playfield as you like; over horizontally periodic content (the golden rule of [PARALLAX.md §3](../../GSXLib/PARALLAX.md)) the growing relative offset simply wraps. The band here is the map's periodic top row, same as its sibling.
* **A decreasing gradient blends downward.** Making the *last* band line land exactly on the playfield offset (`x*32/32 = x`) is what hides the band/playfield boundary; the fast lines live at the top where the discontinuity against the screen edge doesn't exist.
* The per-line table is the same one-add-per-line high-byte trick, run backwards: the accumulator starts at `x*8*64` and *subtracts* `x*8` per line, so its high byte walks `(x*(63-i))>>5` for free.

The raster machinery — custom crt0, minimal asm ISR, one HALT-locked write per scanline, **zero jitter** — is exactly the gsxlib_layers_1px one; read that example's README for the full write-up. The `crt0_raster.s` source is shared from its folder (built locally by this Makefile).

Cost is unchanged: the CPU is dedicated to the band while it runs (32 scanlines ≈ 12% of the frame, parked in HALT or writing), the rest of the frame is regular game time.

Controls: Left/Right scroll, button 1 = 8px/frame turbo, **hold button 2 = flat A/B reference**.

Assets and map are shared with the [gsxlib_parallax](../gsxlib_parallax/README.md) example.

## Building

```
make            (or mingw32-make on Windows)
```
