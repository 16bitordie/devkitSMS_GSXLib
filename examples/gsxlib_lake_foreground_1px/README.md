# gsxlib_lake_foreground_1px

The foreground counterpart of [gsxlib_lake_1px](../gsxlib_lake_1px/README.md): a 1-scanline composite raster that sums the **foreground** depth gradient with the water wobble, instead of the background one. Where the lake is a rippling surface receding *into* the scene, this is a rippling surface *nearer than the playfield* sweeping past overhead — a foreground water/lava sheet, a cave-mouth reflection, low mist.

It is the intersection of three earlier examples:

* from [gsxlib_layers_1px](../gsxlib_layers_1px/README.md): the **HALT machinery** (custom `crt0_raster.s`, minimal asm ISR, pre-write of scanline 0, `ei : halt`-locked writes) that makes true 1-scanline raster rock-steady — shared unchanged;
* from [gsxlib_foreground_1px](../gsxlib_foreground_1px/README.md): the **foreground positional term** (`x * (63-i) / 32` — ~2× at the top, decelerating to exactly 1:1 at the band's lower edge for a seamless blend);
* from [gsxlib_lake_1px](../gsxlib_lake_1px/README.md): the **composition** — per-strip effects are additive terms, so the table just sums two of them.

The per-scanline table sums:

| Term | Formula | Behaviour |
|---|---|---|
| **positional** (foreground) | `x * (63-i) / 32` | depth: line *i* at *(63-i)/32* of the camera — fast (~2×) at the top, easing to 1:1 at the lower edge; frozen when idle |
| **bounded** (wobble) | `sine32[(i + phase) & 31]`, amplitude 4px | a ripple flowing down the 32 lines — always animating, even when idle |

Cost and limitations are the same as [gsxlib_layers_1px](../gsxlib_layers_1px/README.md): the CPU is dedicated to the band while it runs (~12% of the frame), NTSC-tuned. The composition itself is free — the extra term is one table add per line, the expensive part (the HALT-locked write chain) is shared.

Controls: Left/Right scroll, button 1 = 8px/frame turbo, **hold button 2 = flat A/B reference**.

Assets and map are shared with the [gsxlib_parallax](../gsxlib_parallax/README.md) example. To see this and the background [gsxlib_lake_1px](../gsxlib_lake_1px/README.md) at the same time — background lake up top, foreground lake at the bottom — see [gsxlib_lake_split_1px](../gsxlib_lake_split_1px/README.md).

## Building

```
make            (or mingw32-make on Windows)
```
