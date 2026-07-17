# gsxlib_lake_1px

**1-pixel composite raster: layered parallax + water wobble, zero jitter** — the single-scanline version of [gsxlib_lake](../gsxlib_lake/README.md).

It is the intersection of two earlier examples:

* from [gsxlib_layers_1px](../gsxlib_layers_1px/README.md): the **HALT machinery** (custom `crt0_raster.s`, minimal asm ISR, pre-write of scanline 0, `ei : halt`-locked writes) that makes true 1-scanline raster rock-steady;
* from [gsxlib_lake](../gsxlib_lake/README.md): the **composition** — per-strip effects are additive terms, so the table just sums two of them.

Everything is identical to `gsxlib_layers_1px` except the per-scanline table, which now sums:

| Term | Formula | Behaviour |
|---|---|---|
| **positional** (layers) | `x * (i+1) / 32` | depth: line *i* at *(i+1)/32* of the camera speed, far/slow at the top, blending into the 1:1 playfield below — frozen when idle |
| **bounded** (wobble) | `sine32[(i + phase) & 31]`, amplitude 4px | a ripple flowing down the 32 lines — always animating, even when idle |

The result is a depth-layered lake surface that ripples on its own and gains parallax depth as you scroll — at single-scanline resolution.

Cost and limitations are the same as [gsxlib_layers_1px](../gsxlib_layers_1px/README.md): the CPU is dedicated to the band while it runs (~12% of the frame), NTSC-tuned. The composition itself is free — the extra term is one table add per line, the expensive part (the HALT-locked write chain) is shared.

Controls: Left/Right scroll, button 1 = 8px/frame turbo, **hold button 2 = flat A/B reference**.

Assets and map are shared with the [gsxlib_parallax](../gsxlib_parallax/README.md) example. For the same wobble over a *foreground* depth gradient (a rippling sheet nearer than the playfield, sweeping past overhead), see [gsxlib_lake_foreground_1px](../gsxlib_lake_foreground_1px/README.md).

## Building

```
make            (or mingw32-make on Windows)
```
