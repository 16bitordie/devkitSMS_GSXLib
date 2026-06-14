# GSXLib metatile properties — recommended export format

This document specifies the **recommended, game-side convention** for
exporting editable metatile properties (collision, interactivity, terrain
type...) alongside GSXLib backgrounds. The engine itself never reads these
tables — they are pure game data — but exporting them in this shape lets
games keep **16×16 px gameplay granularity regardless of the metatile
size**, at the cost of two shift instructions.

The working reference implementation is the `gsxlib_demo` example
(`metatilesPropsLUT` + `metatilePropsAt()`).

---

## 1. The problem this solves

With 2×2 metatiles (16×16 px), "one property per metatile" *is* 16×16
granularity — the granularity SMS gameplay traditionally needs (character
widths, doors, pickups). With 4×4 or 8×8 metatiles, one property per
metatile would mean 32×32 or 64×64 collision blocks: a single metatile
containing three solid tree quadrants and one walkable path corner becomes
unrepresentable — either the path blocks or the trees don't.

The fix: properties are **not attached to the metatile, but to each 16×16
subcell inside it** — 1 subcell in MT2, 4 in MT4, 16 in MT8. "Whole-metatile
properties" remain expressible as the degenerate case where every subcell
carries the same value, so one format covers both styles.

Note the complementary layer that already exists *below* this one: bits
15-13 of every nametable entry are free per-8×8-tile properties that travel
inside the metatile definitions (see FORMATS.md §3) and are retrievable with
`GSL_tileLookup()`. The layering is:

| Granularity | Mechanism |
|---|---|
| 8×8 (per tile) | free bits 15-13 of the nametable entry |
| 16×16 (per subcell) | the LUTs specified here |
| whole metatile | subcell LUTs with all subcells equal |

## 2. Common rules

* All LUTs are indexed by the **packed metatile ID** (the rotated form
  stored in the scrolltable, see FORMATS.md §1), so game code can index them
  directly with `*GSL_metatileLookup(x,y)` — zero conversions at runtime.
* Index 0 (the reserved table header) and any index not corresponding to an
  existing definition are never read: fill with 0.
* Subcell indices are row-major from the top-left:

```
   MT4 (4 subcells)            MT8 (16 subcells)
   ┌────┬────┐                 ┌────┬────┬────┬────┐
   │ 0  │ 1  │                 │ 0  │ 1  │ 2  │ 3  │
   ├────┼────┤                 ├────┼────┼────┼────┤
   │ 2  │ 3  │                 │ 4  │ 5  │ 6  │ 7  │
   └────┴────┘                 ├────┼────┼────┼────┤
                               │ 8  │ 9  │ 10 │ 11 │
                               ├────┼────┼────┼────┤
                               │ 12 │ 13 │ 14 │ 15 │
                               └────┴────┴────┴────┘
```

  computed from map pixel coordinates as:

```c
/* MT4 */  subcell = ((y & 16) >> 3) | ((x & 16) >> 4);          /* 0..3  */
/* MT8 */  subcell = ((y & 48) >> 2) | ((x & 48) >> 4);          /* 0..15 */
```

## 3. Boolean properties (1 bit per subcell)

| Size | Subcells | Bits per property | Plane size (256 entries) |
|---|---|---|---|
| MT2 | 1 | 1 | 256 bytes (up to **8 properties** per byte, bits 0-7) |
| MT4 | 4 | 4 (a nibble) | 256 bytes (**2 properties** per byte: bits 0-3 and 4-7) |
| MT8 | 16 | 16 (a word) | 512 bytes (**1 property** per little-endian word) |

Reading, per size (`id = *GSL_metatileLookup(x, y)`):

```c
/* MT2: bit N = property N of the whole metatile */
props = lut[id];

/* MT4: shift by the subcell, then bit 0 = property A, bit 4 = property B */
props = lut[id];
if (x & 16) props >>= 1;
if (y & 16) props >>= 2;

/* MT8: pick the byte (top/bottom half), then test the subcell bit */
const unsigned char bitmask[8] = {1,2,4,8,16,32,64,128};
n = ((y & 48) >> 2) | ((x & 48) >> 4);
set = lut[(id << 1) | (n >> 3)] & bitmask[n & 7];
```

(The MT4 form is exactly `metatilePropsAt()` in `gsxlib_demo`: low nibble =
walkable, high nibble = dungeon entrance.)

## 4. Multi-valued properties (N bits per subcell)

For non-boolean values (terrain type, damage level...), use one nibble or
byte per subcell; the plane size is `256 × subcells × bits / 8`:

| | nibble values (0-15) | byte values (0-255) |
|---|---|---|
| MT2 | 128 bytes (packed) or 256 (1/entry) | 256 bytes |
| MT4 | 512 bytes (2 bytes/entry) | 1 KiB |
| MT8 | 2 KiB (8 bytes/entry) | 4 KiB |

Layout rule: subcells in index order, lowest bits first within each byte.

## 5. Editor UI guidance

* The property editor of a metatile shows a **subcell grid** (1×1 for MT2,
  2×2 for MT4, 4×4 for MT8) where each property is painted per subcell.
* Offer a *fill-all* action so the simple "whole metatile is solid" workflow
  stays one click.
* Default every subcell to 0 so unused entries and the reserved index 0 are
  naturally correct.

## 6. Worked example

A 4×4 "forest edge" metatile with packed ID `0x6A`: trees in subcells 0, 1
and 3, a walkable path corner in subcell 2; nothing is a dungeon entrance.
With property A (bits 0-3) = walkable, property B (bits 4-7) = entrance:

```
walkable nibble = 0b0100  (only subcell 2)     entrance nibble = 0b0000
lut[0x6A] = 0x04
```

The game at map pixel (x,y) inside that metatile:

```c
props = lut[*GSL_metatileLookup(x, y)];   /* 0x04 */
if (x & 16) props >>= 1;
if (y & 16) props >>= 2;
walkable = props & 1;     /* 1 only in the bottom-left 16x16 */
```

## 7. Beyond properties: other per-subcell tables

The same subcell indexing extends to any per-subcell game data. `gsxlib_demo`
uses it for **destruction**: `metatilesDestructionLUT[subcell][id]` gives the
replacement metatile when that subcell is destroyed (with all reachable
combinations pregenerated at export time — see the demo's `derive_demo.py`
for the closure algorithm an editor would implement for destructible maps).
