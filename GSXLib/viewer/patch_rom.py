#!/usr/bin/env python3
"""Reference implementation of the GSXLib viewer ROM patcher.

This mirrors, validation by validation, what an editor integration must do
(see VIEWER.md): take a viewer template ROM and inject the background data
at the fixed offsets. No toolchain involved.

usage (metatile background, mt = 2/4/8):
  patch_rom.py <template.sms> <output.sms> --mt N
               --tiles tiles.bin --palette palette.bin
               --scrolltable scrolltable.bin --metatiles metatiles.bin
               [--sprite-palette sprite_palette.bin]
               [--strips strips.bin] [--lock-y]

usage (raw tilemap background):
  patch_rom.py <template_raw.sms> <output.sms> --mt raw
               --tiles tiles.bin --palette palette.bin --tilemap map.bin
               [--sprite-palette sprite_palette.bin]
               [--strips strips.bin] [--lock-y]

--sprite-palette fills CRAM 16-31, used by nametable entries with the
palette-select bit (bit 11) set; omitted, those entries render black.
--strips is a strip table (PARALLAX.md section 5): the viewer scrolls the
screen's strips each their own way, the window locked at the top of the map.
--lock-y keeps the window at the top without strips (a map padded below to
the viewer's minimum height, say).
"""

import argparse, sys

BANK2_OFFSET     = 0x8000          # metatile definitions
BANK3_OFFSET     = 0xC000          # descriptor + palettes + tiles + scrolltable [+ strips]
BANK_SIZE        = 16384
DATA_VERSION     = 3               # v3: v2 + descriptor flags (byte 8) and the strip table
FLAG_STRIPS      = 0x01            # a strip table follows the scrolltable (raw: the tiles)
FLAG_LOCK_Y      = 0x02            # the window stays at the top of the map
TILES_MAX        = 14336           # 448 tiles (VRAM up to the nametable)
SCROLLTABLE_MAX  = 4109            # 13-byte header + 4096 cells (viewer RAM copy)
STRIPS_MAX       = 8               # strips in a table (GSL_STRIPS_MAX)
SCREEN_ROWS      = 24
MIN_MAP = {2: (17, 14), 4: (9, 7), 8: (5, 4)}     # min metatiles (w, h) per size
BYTES_PER_DEF = {2: 8, 4: 32, 8: 128}

def fail(msg): sys.exit(f"error: {msg}")

def word(b, o): return b[o] | (b[o+1] << 8)

p = argparse.ArgumentParser()
p.add_argument('template'); p.add_argument('output')
p.add_argument('--mt', required=True, choices=('2', '4', '8', 'raw'))
p.add_argument('--tiles', required=True)
p.add_argument('--palette', required=True)
p.add_argument('--sprite-palette', dest='sprite_palette')
p.add_argument('--scrolltable'); p.add_argument('--metatiles')
p.add_argument('--tilemap')
p.add_argument('--strips')
p.add_argument('--lock-y', dest='lock_y', action='store_true')
a = p.parse_args()
raw = a.mt == 'raw'
if raw and not a.tilemap: fail("--mt raw requires --tilemap")
if not raw and not (a.scrolltable and a.metatiles):
    fail("--mt 2/4/8 requires --scrolltable and --metatiles")
mt = 1 if raw else int(a.mt)

rom = bytearray(open(a.template, 'rb').read())
tiles = open(a.tiles, 'rb').read()
palette = open(a.palette, 'rb').read()
sprite_palette = open(a.sprite_palette, 'rb').read() if a.sprite_palette else b''
strips = open(a.strips, 'rb').read() if a.strips else b''

# ---- validations (an editor should perform these same checks) ----

if len(rom) != 65536 or rom[0x7FF0:0x7FF8] != b'TMR SEGA':
    fail("not a valid viewer template ROM")

if len(palette) < 16: palette = palette + bytes(16 - len(palette))   # pad to 16 colors
if len(palette) != 16: fail("palette must be at most 16 bytes")

if len(sprite_palette) < 16: sprite_palette = sprite_palette + bytes(16 - len(sprite_palette))
if len(sprite_palette) != 16: fail("sprite palette must be at most 16 bytes")

if len(tiles) == 0 or len(tiles) % 32: fail("tiles size must be a multiple of 32")
if len(tiles) > TILES_MAX: fail(f"too many tiles (max {TILES_MAX//32})")

if a.strips:
    n = strips[0] if strips else 0
    if not 1 <= n <= STRIPS_MAX: fail(f"strip table: 1 to {STRIPS_MAX} strips")
    if len(strips) != 1 + 4 * n: fail("strip table: its size does not match its count")
    rows = [strips[1 + 4 * i] for i in range(n)]
    if rows[0] != 0 or any(b <= r for r, b in zip(rows, rows[1:])) or rows[-1] >= SCREEN_ROWS:
        fail("strip table: rows must start at 0 and go down the screen")
    if any(strips[2 + 4 * i] > 2 for i in range(n)): fail("strip table: modes are 0, 1 and 2")

if raw:
    bank2_blob = open(a.tilemap, 'rb').read()
    if len(bank2_blob) < 4 + 2: fail("tilemap too short")
    W, H = word(bank2_blob, 0), word(bank2_blob, 2)
    if 4 + W * H * 2 != len(bank2_blob): fail("inconsistent tilemap header")
    if len(bank2_blob) > BANK_SIZE: fail("tilemap too big (max 8190 entries)")
    if W < 32 or H < 24: fail("map smaller than one screen (min 32x24 tiles)")
    bank3_extra = strips
else:
    st = open(a.scrolltable, 'rb').read()
    defs = open(a.metatiles, 'rb').read()
    if len(st) < 13 + 1: fail("scrolltable too short")
    if word(st, 0) != len(st) - 13 or word(st, 0) != word(st, 2) * word(st, 4):
        fail("inconsistent scrolltable header")
    if len(st) > SCROLLTABLE_MAX: fail(f"map too big (max 4096 cells)")
    mw, mh = MIN_MAP[mt]
    if word(st, 2) < mw or word(st, 4) < mh:
        fail(f"map too small for MT{mt} (min {mw}x{mh} metatiles)")
    if (st[12] & 0x03) != {2: 1, 4: 2, 8: 3}[mt]:
        fail("scrolltable OptionByte size code does not match --mt")

    B = BYTES_PER_DEF[mt]
    if len(defs) % B or word(defs, 0) != len(defs):
        fail("inconsistent metatile definitions table")
    if len(defs) > BANK_SIZE: fail("metatile definitions table too big (max 16 KiB)")
    bank2_blob, bank3_extra = defs, st + strips

if 48 + len(tiles) + len(bank3_extra) > BANK_SIZE:
    fail("tiles + scrolltable + strip table exceed the 16 KiB data bank")

# ---- patching: clear both banks, then write the blobs ----

rom[BANK2_OFFSET:BANK2_OFFSET + BANK_SIZE] = bytes(BANK_SIZE)
rom[BANK3_OFFSET:BANK3_OFFSET + BANK_SIZE] = bytes(BANK_SIZE)

rom[BANK2_OFFSET:BANK2_OFFSET + len(bank2_blob)] = bank2_blob

flags = (FLAG_STRIPS if a.strips else 0) | (FLAG_LOCK_Y if a.lock_y else 0)
desc = b'GSXV' + bytes((DATA_VERSION, mt, len(tiles) & 0xFF, len(tiles) >> 8, flags)) + bytes(7)
rom[BANK3_OFFSET:BANK3_OFFSET + 16] = desc
rom[BANK3_OFFSET + 0x10:BANK3_OFFSET + 0x20] = palette
rom[BANK3_OFFSET + 0x20:BANK3_OFFSET + 0x30] = sprite_palette
rom[BANK3_OFFSET + 0x30:BANK3_OFFSET + 0x30 + len(tiles)] = tiles
o = BANK3_OFFSET + 0x30 + len(tiles)
rom[o:o + len(bank3_extra)] = bank3_extra

# (no checksum fixup needed: the header declares a 32 KiB checksum range,
#  which the patched banks do not touch)

open(a.output, 'wb').write(rom)
extra = f", {strips[0]} strips" if a.strips else ""
if raw:
    print(f"OK: {a.output} ({W}x{H} raw tiles, {len(tiles)//32} tile patterns{extra})")
else:
    print(f"OK: {a.output} ({word(st,2)}x{word(st,4)} metatiles, "
          f"{len(tiles)//32} tiles, {len(defs)//B} definitions{extra})")
