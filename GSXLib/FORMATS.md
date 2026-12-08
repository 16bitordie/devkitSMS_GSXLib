# GSXLib data formats

**GSXLib** (General Scroll eXtended Library) is a generalized version of Psidum's GSLib supporting square metatiles of three sizes. It is distributed as three precompiled variants sharing the exact same `GSL_*` API: switching size means linking a different `.rel` and regenerating the data — no game code changes.

| Variant | Metatile | Pixels | Bytes per definition (B) | ID rotation (R) | Max metatiles (incl. #0) |
|---|---|---|---|---|---|
| `GSXLib_MT2.rel` | 2×2 tiles | 16×16 | 8 | 3 | 256 (table ≤ 2 KiB) |
| `GSXLib_MT4.rel` | 4×4 tiles | 32×32 | 32 | 5 | 256 (table ≤ 8 KiB) |
| `GSXLib_MT8.rel` | 8×8 tiles | 64×64 | 128 | 7 | 128 (table ≤ 16 KiB) |

The MT2 formats are **byte-compatible with GSLib 1.0**: existing GSLib data works unmodified with `GSXLib_MT2.rel`.

Two binary artifacts feed the engine: the **scrolltable** (the map) and the **metatile definitions table**. A third one (the **properties LUT**) is a game-side convention the engine does not consume, but its recommended layout is specified here too.

---

## 1. Packed metatile IDs

Everywhere a metatile is referenced by ID (scrolltable cells, game-side constants, properties LUT indices), the ID is stored in **packed form**: the definition index rotated left by R bits (R = log2(B), see table above):

```
packed = ROL8(index, R)        i.e.  ((index << R) | (index >> (8 - R))) & 0xFF
index  = ROR8(packed, R)       i.e.  ((packed >> R) | (packed << (8 - R))) & 0xFF
```

Rationale: at runtime the engine needs `index × B` (the byte offset of the definition inside the table). The packed byte *is* that 16-bit product folded into 8 bits; the engine unfolds it with two AND masks instead of a multiplication. The transformation is a bijection — no information is lost.

Worked example (MT2, R=3): definition index 34 = `0b00100010` → packed = `0b00010001` = 17.

C# reference implementation for an exporter:

```csharp
// r: 3 for 2x2, 5 for 4x4, 7 for 8x8
static byte PackMetatileId(byte index, int r) => (byte)((index << r) | (index >> (8 - r)));
static byte UnpackMetatileId(byte packed, int r) => (byte)((packed >> r) | (packed << (8 - r)));
```

Definition index 0 is reserved (it is the definitions table header, see §3) and must never appear in a map. Conveniently, `packed(0) == 0`.

---

## 2. Scrolltable

A 13-byte header followed by one byte per map cell (the packed metatile ID), row-major: left to right, then top to bottom. All words are little-endian.

| Offset | Size | Field | Value |
|---|---|---|---|
| 0 | word | ScrolltableSize | `WidthInMetatiles × HeightInMetatiles` (size of the body, in bytes) |
| 2 | word | WidthInMetatiles | map width, in metatiles |
| 4 | word | HeightInMetatiles | map height, in metatiles |
| 6 | word | WidthInPixels | `WidthInMetatiles × metatile pixels` |
| 8 | word | HeightInPixels | `HeightInMetatiles × metatile pixels` |
| 10 | word | VerticalAddition | `WidthInMetatiles × floor(216 / metatile pixels)` → width × **13** (MT2) / × **6** (MT4) / × **3** (MT8). (216 = the 224 px tall nametable minus one 8 px tile row: the engine uses this to locate the incoming bottom row while scrolling down.) |
| 12 | byte | OptionByte | see below |
| 13 | ... | map body | `ScrolltableSize` packed IDs |

**OptionByte** layout:

| Bits | Meaning |
|---|---|
| 1-0 | metatile size code: `01` = 2×2, `10` = 4×4, `11` = 8×8 (`00` = unspecified / legacy GSLib file) |
| 6-2 | reserved, write 0 |
| 7 | reserved (GSLib legacy), write 0 |

The release builds of the engine ignore the OptionByte entirely (zero runtime cost); debug builds may assert that the size code matches the linked variant, catching lib/data mismatches early.

The scrolltable may live in ROM if the map never changes, or be copied to RAM when the game needs to modify it at runtime (`GSL_metatileUpdate` / `GSL_metatileUpdateCustom`).

---

## 3. Metatile definitions table

A sequence of fixed-size definitions, **B bytes each** (8 / 32 / 128). A definition holds the metatile's N×N nametable entries, row-major (top row left-to-right first), each entry a little-endian word in standard SMS nametable format:

| Bits | Meaning |
|---|---|
| 8-0 | pattern (tile) number |
| 9 | horizontal flip |
| 10 | vertical flip |
| 11 | palette select (0 = BG palette, 1 = sprite palette) |
| 12 | priority (tile in front of sprites) |
| 15-13 | unused by the VDP — **free for editor/game-defined per-tile properties** |

The engine copies entries to VRAM verbatim, so bits 15-13 travel along at no cost and can be read back by the game via `GSL_tileLookup()`.

**Definition #0 is reserved** and doubles as the table header (padded with zeros up to B bytes):

| Offset | Size | Field |
|---|---|---|
| 0 | word | table size in bytes (`definition count × B`) |
| 2 | byte | reserved, write 0 |
| 3 | byte | CollisionCount (game-side convention, exposed via `GSL_getCollisionCount()`; write 0 if unused) |
| 4 .. B-1 | | reserved, write 0 |

The whole table must be addressable while the engine runs (do not split it across banks). Size caps: 2 KiB (MT2), 8 KiB (MT4), 16 KiB (MT8 — hence the 128 definitions limit).

---

## 4. Properties LUT (recommended, not consumed by the engine)

The metatile properties edited in the editor (collision flags, etc.) should be exported as planes **indexed by the packed ID** and carrying one value per 16×16 **subcell** of the metatile (1 subcell in MT2, 4 in MT4, 16 in MT8), so games keep 16×16 gameplay granularity at any metatile size:

```c
properties = metatilePropsLUT[*GSL_metatileLookup(x, y)];   /* then shift by the subcell */
```

The complete specification (layouts per size, subcell indexing, reading code, editor UI guidance) is in **[PROPERTIES.md](PROPERTIES.md)**.

(Per-*tile* properties need no separate export: they ride in bits 15-13 of each nametable entry, see §3.)

---

## 5. Per-variant constraints

| | MT2 | MT4 | MT8 |
|---|---|---|---|
| Min map width (engine reads a strip of screen+1 metatiles) | 17 mt (272 px) | 9 mt (288 px) | 5 mt (320 px) |
| Min map height (the 224 px nametable is fully populated) | 14 mt (224 px) | 7 mt (224 px) | 4 mt (256 px) |
| Min map height, sideways-only modules (`GSXLib_MTn_H.rel`: the screen's 24 rows) | 12 mt (192 px) | 6 mt (192 px) | 3 mt (192 px) |
| Max `GSL_metatileUpdate`/`Custom` calls per frame | 8 | 4 | 2 |
| Scroll speed (per `GSL_scroll` axis component) | -8..+8 px | -8..+8 px | -8..+8 px |

The window position passed to `GSL_positionWindow` must keep the whole screen inside the map: `0 ≤ x ≤ WidthInPixels-256`, `0 ≤ y ≤ HeightInPixels-192`. The sideways-only modules keep y at 0 whatever is passed: a map taller than 192 px shows its top rows, and `VerticalAddition` goes unused.

---

## 6. Compatibility summary

* MT2 data ⇄ GSLib 1.0 data: identical (the OptionByte size code is new but optional, and GSLib ignores that byte too).
* The `GSL_*` API is identical across GSXLib variants and GSLib itself: a game switches metatile size by relinking and regenerating data only.
* The sideways-only modules take the same data as the full ones, and the same calls (y ignored): a map tall enough for the full modules runs on either, and one 192 px tall on the sideways-only ones with no padding.
