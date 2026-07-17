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
the data version is unknown, the metatile size doesn't match the template, or
the map exceeds the RAM budget.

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
| `0xC030 + tiles_size` | ≤ 4109 | **scrolltable** (13-byte header + map body) | — |

The sprite palette fills CRAM colors 16-31, which background tiles select with
nametable bit 11 (the palette-select bit) — the second palette of a
dual-palette export. Backgrounds that never set bit 11 can write 16 zero
bytes (the patcher does this when no sprite palette is supplied).

Descriptor layout (16 bytes at `0xC000`):

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic: ASCII `GSXV` |
| 4 | 1 | data version: `2` (v1 ROMs — 16-byte palette slot, tiles at `0xC020` — are rejected by v2 viewers) |
| 5 | 1 | background type: `1` = raw tilemap, `2` / `4` / `8` = metatile size in tiles (must match the template) |
| 6 | 2 | `tiles_size` in bytes, little-endian |
| 8 | 8 | reserved, write 0 |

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
  total ≤ **4109 bytes** (≤ 4096 map cells — the viewer's RAM copy budget),
  minimum map size 17×14 (MT2) / 9×7 (MT4) / 5×4 (MT8) metatiles,
  OptionByte size code matching the chosen template
* metatile definitions: `size word == file length`, multiple of 8/32/128, ≤ 16384
* combined: `48 + tiles_size + scrolltable_size ≤ 16384`

For the **raw** template, replace the scrolltable/definitions checks with:

* tilemap: `4 + width*height*2 == file length`, ≤ 16384 bytes,
  width ≥ 32 and height ≥ 24 (at least one screen)
* combined: `48 + tiles_size ≤ 16384` (the tilemap has its own bank)

`patch_rom.py` in this folder is the **reference implementation** of the
patcher including all these checks — keep the C# port in sync with it.

## 3. C# integration sketch

```csharp
static class ViewerRom
{
    const int Bank2 = 0x8000, Bank3 = 0xC000, BankSize = 16384;

    public static void Patch(string templatePath, string outputPath, int metatileSize,
                             byte[] tiles, byte[] palette, byte[] spritePalette,
                             byte[] scrolltable, byte[] defs)
    {
        var rom = File.ReadAllBytes(templatePath);
        // ... run the validations of section 2 here ...

        Array.Clear(rom, Bank2, BankSize);
        Array.Clear(rom, Bank3, BankSize);

        defs.CopyTo(rom, Bank2);

        rom[Bank3 + 0] = (byte)'G'; rom[Bank3 + 1] = (byte)'S';
        rom[Bank3 + 2] = (byte)'X'; rom[Bank3 + 3] = (byte)'V';
        rom[Bank3 + 4] = 2;
        rom[Bank3 + 5] = (byte)metatileSize;
        rom[Bank3 + 6] = (byte)(tiles.Length & 0xFF);
        rom[Bank3 + 7] = (byte)(tiles.Length >> 8);

        palette.CopyTo(rom, Bank3 + 0x10);          // pre-padded to 16 bytes
        spritePalette.CopyTo(rom, Bank3 + 0x20);    // pre-padded to 16 bytes
        tiles.CopyTo(rom, Bank3 + 0x30);
        scrolltable.CopyTo(rom, Bank3 + 0x30 + tiles.Length);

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

## 5. Testing the pipeline

A known-good end-to-end test (it patches the MT4 template with the map of the
`gsxlib_scroll` example):

```
python patch_rom.py gsxlib_viewer_mt4.sms preview_test_mt4.sms --mt 4 \
    --tiles tiles.bin --palette palette.bin \
    --scrolltable scrolltable.bin --metatiles metatiles.bin
```

(`--sprite-palette sprite_palette.bin` is optional in both pipelines: omit it
and nametable entries with bit 11 set render black, like unpatched CRAM.)

`preview_test_mt4.sms` must show the same background as
`examples/gsxlib_scroll/gsxlib_scroll_mt4.sms`. Running an **unpatched**
template must show the `NO DATA - PATCH THIS ROM` screen.

The raw pipeline is tested the same way (a raw tilemap export of the same
map must look identical):

```
python patch_rom.py gsxlib_viewer_raw.sms preview_test_raw.sms --mt raw \
    --tiles tiles.bin --palette palette.bin --tilemap map.bin
```
