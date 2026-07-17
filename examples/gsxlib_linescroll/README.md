# gsxlib_linescroll

**Per-line raster effects** over a GSXLib background — the limit case of the strip model in [PARALLAX.md](../../GSXLib/PARALLAX.md): the top 32 scanlines are split into **15 independent two-scanline strips** (plus the playfield entry), rebuilt every frame.

One source, **four ROMs** — the effect is chosen at build time (`-DLINE_MODE=N`, the Makefile builds all four):

| ROM | Effect | Lesson |
|---|---|---|
| `gsxlib_wobble.sms` | a 4px sine wave rippling down the band | *bounded-phase* tables: the classic SMS water/heat effect, zero divergence |
| `gsxlib_flow.sms` | each strip drifts at its own constant speed on top of the camera: 2.0 px/frame at the top easing to 0.25 at the bottom | *autonomous flow*: the speed gradient is visible even when idle, integrated in 8.8 fixed point |
| `gsxlib_elastic.sms` | strips lead the camera motion with graduated speeds up to a graduated cap (~24px → ~2px), easing back into alignment when you stop | the *motion-coupled* gradient: the band leans into the movement and straightens when idle, zero divergence |
| `gsxlib_layers.sms` | the [gsxlib_parallax](../gsxlib_parallax/README.md) effect taken to 2-scanline strips: strip *i* at *(i+1)/16* of the camera speed, frozen when idle, blending into the 1:1 playfield | *camera-relative depth layers* at the finest stable granularity: widely-spread factors make every layer's speed distinct; exact per-strip products keep the motion smooth. Layers drift apart as you travel — that *is* the depth illusion, ideal for bands drawn as horizontal layers |

Shared machinery in all four (specified in [PARALLAX.md §6](../../GSXLib/PARALLAX.md)):

* **2-scanline granularity** (reg 10 = 1) — the minimum stable rate from a C handler: the SMSlib ISR dispatch plus the handler costs ~300 cycles, more than one 228-cycle scanline (for true single-line effects see [gsxlib_layers_1px](../gsxlib_layers_1px/README.md), which replaces the C handler with the HALT method)
* the **k+2 mapping**: the walk starts at index 1, the VBlank-written value covers the first lines
* **stopping the chain**: after the last value, reg 10 = 255 silences the rest of the frame; VBlank re-arms
* the **synchronization rule**: tables are rebuilt inside VBlank, after `GSL_VBlank()`
* the **golden rule, per line**: the effect band is horizontally periodic map content

CPU cost: 16 interrupts/frame ≈ 8%.

Controls: Left/Right scroll, button 1 = 8px/frame turbo, **hold button 2 = flat A/B reference** (same interrupt machinery, no effect).

Assets and map are shared with the [gsxlib_parallax](../gsxlib_parallax/README.md) example.

## Building

```
make            (or mingw32-make on Windows)
```
