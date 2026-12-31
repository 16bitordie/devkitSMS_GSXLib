# GSXLib background viewer — editor integration guide

The viewer makes a "**test background in emulator**" button possible *without
shipping or invoking any compiler*: the viewer program never changes, only the
data does, so the editor simply **patches its exported binaries into a
prebuilt template ROM** at fixed offsets and launches the emulator. The whole
preview takes milliseconds and has no external dependencies besides the
emulator itself.

There are four template ROMs (64 KiB each) — the editor picks the one
matching the current project:

| Template | Background type |
|---|---|
| `gsxlib_viewer_mt2.sms` | 2×2 tile metatiles (16×16 px), GSXLib engine |
| `gsxlib_viewer_mt4.sms` | 4×4 tile metatiles (32×32 px), GSXLib engine |
| `gsxlib_viewer_mt8.sms` | 8×8 tile metatiles (64×64 px), GSXLib engine |
| `gsxlib_viewer_raw.sms` | **raw tilemap** (plain 8×8 tiles, no metatiles), built-in scroller |

The viewer scrolls the map with the D-Pad (button 1 = 8px/frame turbo), hides
the leftmost column, and shows a diagnostic screen if the ROM is unpatched,
the data version is unknown, the metatile size doesn't match the template,
the map exceeds the viewer's limit, `GSL_stripsInit` refuses the strip table
(the screen says why: `STRIPS: BAD COUNT`, `BAD LINES`, `BAD MODE OR FLAG`,
`BAD WAVE`, `TOO MANY`, `BAD COLORS`), or `GSL_animInit` refuses the animation table
(`ANIMATIONS: BAD VERSION`, `BAD COUNT`, `TOO MANY TILES`, `BAD ANIMATION`).

With a **strip table** (data version 3; the table either version,
[PARALLAX.md](../PARALLAX.md) §5) the viewer scrolls the screen's strips each
their own way with GSXStrips, as the game's line interrupt would - strips on
any line, gradients, waves (tapered ones too), a value every line or every 2,
colours of their own - and, when they run, keeps the window at the top of the map (strips are rows
of the screen) and 8 px short of its right edge (PARALLAX.md §3). The templates link
`crt0_strips.rel`, the strips' interrupt dispatch.

With an **animation table** (data version 4, [ANIMATION.md](../ANIMATION.md)
§3) the viewer plays the background's tile and palette animations with
GSXAnim, the tileset loaded at VRAM tile 0: every first frame written before
the display comes on, then each VBlank the colours that change and as many
tiles as the rest of the VBlank has room for - the viewer reads the V counter
once its own writes (the map's column and row, the strips) are done, and
passes what is left as `GSL_animVBlank`'s budget (ANIMATION.md §5), so its
writes never run into the display, even scrolling in turbo both ways at
once. Button 2 launches the animations one by one, in their order in the
table (the ones the game starts wait for it).

At run time bank 3 stays mapped in **slot 1** (`0x4000`), where bank 1 was:
the viewer's code all fits in bank 0 (it checks, and stops on `CODE PAST
BANK 0` if a rebuild ever spills over), so the scrolltable, the strip table
and the animation table are read where they are, with bank 2 in slot 2. The
patch contract below is in ROM file offsets and doesn't depend on it.

---

## 1. The patch contract (ROM file offsets)

All data formats are the ones in [FORMATS.md](../FORMATS.md) — i.e. exactly
what the editor already exports.

| ROM offset | Size | Content (metatile templates) | Content (raw template) |
|---|---|---|---|
| `0x8000` | ≤ 16384 | **metatile definitions table** (incl. reserved definition #0) | **raw tilemap** (see below) |
| `0xC000` | 16 | **descriptor** (see below) | descriptor |
| `0xC010` | 16 | **BG palette** (pad with 0 if fewer colors) | BG palette |
| `0xC020` | 16 | **sprite palette** (pad with 0 if fewer colors) | sprite palette |
| `0xC030` | `tiles_size` | **tiles** (raw 4bpp planar, ≤ 14336 bytes = 448 tiles) | tiles |
| `0xC030 + tiles_size` | ≤ 4109 | **scrolltable** (13-byte header + map body) | strip table (optional) |
| after the scrolltable | ≤ 320 | **strip table** (optional, either version, PARALLAX.md §5; ≤ 108 with no colours) | animation table (optional, after the strip table if any) |
| after the strip table, or the scrolltable | — | **animation table** (optional, ANIMATION.md §3) | — |

The sprite palette fills CRAM colors 16-31, which background tiles select with
nametable bit 11 (the palette-select bit) — the second palette of a
dual-palette export. Backgrounds that never set bit 11 can write 16 zero
bytes (the patcher does this when no sprite palette is supplied).

Descriptor layout (16 bytes at `0xC000`):

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic: ASCII `GSXV` |
| 4 | 1 | data version: `4` with an animation table, else `3` (v4 viewers read `2` to `4`: `2` has no flags; v1 ROMs — 16-byte palette slot, tiles at `0xC020` — are rejected) |
| 5 | 1 | background type: `1` = raw tilemap, `2` / `4` / `8` = metatile size in tiles (must match the template) |
| 6 | 2 | `tiles_size` in bytes, little-endian |
| 8 | 1 | flags: bit 0 = a strip table follows the map data (the scrolltable; for the raw template, the tiles); bit 1 = keep the window at the top of the map (no vertical scroll — for a map padded below to the minimum height, say); bit 2 = an animation table follows (the strip table if there is one, else the map data; data version 4). The other bits 0 |
| 9 | 7 | reserved, write 0 |

**Raw tilemap format** (for `gsxlib_viewer_raw.sms`, patched at `0x8000`):
a 4-byte header — width and height **in tiles**, little-endian words — followed
by `width × height` full 2-byte nametable entries, row-major. Since entries
are the native VDP format, per-tile flips, palette select, priority and the
3 free bits all work with no metatile definition limit. Maximum 8190 entries
(16380 bytes — e.g. 128×63 tiles = 1024×504 px); minimum 32×24 tiles (one
screen).

**No checksum fixup is needed**: the template's SEGA header declares a 32 KiB
checksum range (`0x4C` size/region code), and the patched banks live above
32 KiB, so the checksum stays valid no matter what you write there.

Recommended hygiene: zero-fill both 16 KiB banks before writing the blobs
(stale data from a previous, larger preview could otherwise linger).

## 2. Validations the editor should perform before patching

* template: file is 65536 bytes and contains `TMR SEGA` at `0x7FF0`
* tiles: size > 0, multiple of 32, ≤ 14336
* palettes: each ≤ 16 bytes (pad to 16; a missing sprite palette is all zeros)
* scrolltable: header consistent (`size == width*height == len-13`),
  total ≤ **4109 bytes** (≤ 4096 map cells — the viewer's limit),
  minimum map size 17×14 (MT2) / 9×7 (MT4) / 5×4 (MT8) metatiles,
  OptionByte size code matching the chosen template
* metatile definitions: `size word == file length`, multiple of 8/32/128, ≤ 16384
* strip table (when there is one): what `GSL_stripsInit` accepts, in its order
  — version 1: 1 to 8 strips of 4 bytes, rows; version 2 (first byte `0xF2`):
  1 to 16 strips, each 4 bytes plus what its flags add (2 for a gradient, 4
  for a wave, 1 more for a tapered one, 1 for colours and 4 for each line of
  them), lines; its length what its strips make; the first strip on line 0,
  each next one lower, all above line 192 (row 24); modes 0, 1 or 2 and no
  flag that doesn't exist (version 1: none at all), tapered only with a wave;
  waves of 1 to 31 px (a tapered one, at one end at least: the other may have
  0), 2 lines long or more, 2 at the most; 1 to 11 lines of colours, each of
  an entry from 0 to 29 (plus 0x80, only in a strip of one line of them that
  isn't the top one), on no strip that starts above line 4 nor on any if the
  top one has none; then 128 line interrupts at the most (one for each line
  the scroll changes on, line 0 aside: a strip's first, each of a gradient's
  or wave's values), 8 gradients (of 2 values or more), tapered waves of 127
  values, and 512 bytes of RAM for the waves: 256 each plain one, and a
  tapered one of 2 values or more 69 + its values + twice the px each reaches
  (PARALLAX.md §5; `taper_room()` in `patch_rom.py`); and last, every strip's
  lines of colours over before the next strip with colours, or the screen's
  bottom, and 240 bytes of RAM for all of them (PARALLAX.md §5).
  `strip_table()` in `patch_rom.py` is the reference
* animation table (when there is one): what `GSL_animInit` accepts, in its
  order (ANIMATION.md §3) — first byte `0xA1`; at most 16 tile and 8
  palette animations; each with no flag but `ONCE`, `BY_GAME` and `SHOWN`,
  1 to 255 steps and every step 1 to 255 ticks; a tile animation 1 to 64
  tiles, all of them together 64 at the most; a palette one 1 to 16
  entries, in 1 to as many runs, their lengths adding up to its entries —
  and every offset inside the table. `anim_table()` in `patch_rom.py` is
  the reference
* combined: `48 + tiles_size + scrolltable_size + strip_table_size +
  animation_table_size ≤ 16384`

A map shorter than the minimum height but at least one screen tall — a stage
that only scrolls sideways — can be shown all the same: repeat its last row of
metatiles down to the minimum (the header's body size, height and height in
pixels follow; the vertical addition depends on the width alone) and set flag
bit 1, so that the repeats never show.

For the **raw** template, replace the scrolltable/definitions checks with:

* tilemap: `4 + width*height*2 == file length`, ≤ 16384 bytes,
  width ≥ 32 and height ≥ 24 (at least one screen)
* combined: `48 + tiles_size + strip_table_size + animation_table_size ≤ 16384`
  (the tilemap has its own bank)

`patch_rom.py` in this folder is the **reference implementation** of the
patcher including all these checks — keep the C# port in sync with it.

## 3. C# integration sketch

```csharp
static class ViewerRom
{
    const int Bank2 = 0x8000, Bank3 = 0xC000, BankSize = 16384;

    public static void Patch(string templatePath, string outputPath, int metatileSize,
                             byte[] tiles, byte[] palette, byte[] spritePalette,
                             byte[] scrolltable, byte[] defs, byte[]? strips, bool lockY,
                             byte[]? animations)
    {
        var rom = File.ReadAllBytes(templatePath);
        // ... run the validations of section 2 here ...

        Array.Clear(rom, Bank2, BankSize);
        Array.Clear(rom, Bank3, BankSize);

        defs.CopyTo(rom, Bank2);

        rom[Bank3 + 0] = (byte)'G'; rom[Bank3 + 1] = (byte)'S';
        rom[Bank3 + 2] = (byte)'X'; rom[Bank3 + 3] = (byte)'V';
        rom[Bank3 + 4] = (byte)(animations != null ? 4 : 3);
        rom[Bank3 + 5] = (byte)metatileSize;
        rom[Bank3 + 6] = (byte)(tiles.Length & 0xFF);
        rom[Bank3 + 7] = (byte)(tiles.Length >> 8);
        rom[Bank3 + 8] = (byte)((strips != null ? 1 : 0) | (lockY ? 2 : 0) |
                                (animations != null ? 4 : 0));

        palette.CopyTo(rom, Bank3 + 0x10);          // pre-padded to 16 bytes
        spritePalette.CopyTo(rom, Bank3 + 0x20);    // pre-padded to 16 bytes
        tiles.CopyTo(rom, Bank3 + 0x30);
        scrolltable.CopyTo(rom, Bank3 + 0x30 + tiles.Length);
        int after = Bank3 + 0x30 + tiles.Length + scrolltable.Length;
        strips?.CopyTo(rom, after);
        animations?.CopyTo(rom, after + (strips?.Length ?? 0));

        File.WriteAllBytes(outputPath, rom);
    }
}
```

Launching (and relaunching) the emulator:

```csharp
private Process? _emulator;

private void LaunchPreview(string romPath)
{
    if (_emulator is { HasExited: false })
        _emulator.Kill();                       // one preview instance at a time

    _emulator = Process.Start(new ProcessStartInfo
    {
        FileName = Settings.EmulatorPath,       // user-configurable, see below
        Arguments = $"\"{romPath}\"",
        UseShellExecute = false
    });
}
```

Practical notes:

* **Emulator path is a user setting** (like every SMS tool does). Recommend
  **Emulicious** as default (cross-platform, best debugger); MEKA and Mednafen
  also accept the ROM path as the first argument. If the user points to
  `Emulicious.jar` instead of the exe, run `java -jar Emulicious.jar <rom>`.
* Write the preview to a **stable path** (e.g. `%TEMP%/youreditor/preview.sms`):
  users who prefer to keep their emulator open can simply reload (Ctrl+R in
  Emulicious) instead of letting the editor respawn it.
* The kill-previous-instance approach above is the simplest reliable behavior;
  offer a "reuse running emulator" toggle later if users ask.

## 4. Rebuilding the templates

Only needed when the viewer program itself changes (the editor never does this):

```
cd GSXLib/viewer
make            (or mingw32-make on Windows; SDCC + ihx2sms required)
```

They link GSXLib's distributed modules (`GSXLib_MT*.rel`, `GSXStrips.lib`,
`GSXAnim.lib`, `crt0_strips.rel` in `GSXLib/`): rebuild those in `GSXLib/src`
and copy them up first when GSXLib changes. The code must stay in bank 0
(the `_GSFINAL` area below `0x4000` in the `.map`; a template that spills
over stops on `CODE PAST BANK 0`).

## 5. Testing the pipeline

A known-good end-to-end test (it patches the MT4 template with the map of the
`gsxlib_scroll` example):

```
python patch_rom.py gsxlib_viewer_mt4.sms preview_test_mt4.sms --mt 4 \
    --tiles tiles.bin --palette palette.bin \
    --scrolltable scrolltable.bin --metatiles metatiles.bin
```

(`--sprite-palette sprite_palette.bin` is optional in both pipelines: omit it
and nametable entries with bit 11 set render black, like unpatched CRAM.
`--strips strips.bin` adds a strip table, `--lock-y` sets flag bit 1, and
`--anims animations.bin` adds an animation table, data version 4.)

`preview_test_mt4.sms` must show the same background as
`examples/gsxlib_scroll/gsxlib_scroll_mt4.sms`. Running an **unpatched**
template must show the `NO DATA - PATCH THIS ROM` screen.

The raw pipeline is tested the same way (a raw tilemap export of the same
map must look identical):

```
python patch_rom.py gsxlib_viewer_raw.sms preview_test_raw.sms --mt raw \
    --tiles tiles.bin --palette palette.bin --tilemap map.bin
```

Headless, the templates are checked against models on ONIKIRI's `smsprof`:
`examples/gsxlib_strips_test/check/viewer.py` (the strips) and
`examples/gsxlib_anim_test/check/viewer.py` (the animations: VRAM and CRAM
after every `GSL_animVBlank`, the first frames, the launches, and the
VBlank's writes over before the display, scrolling in turbo both ways).
