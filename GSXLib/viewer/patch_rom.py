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
               [--strips strips.bin] [--lock-y] [--anims animations.bin]

usage (raw tilemap background):
  patch_rom.py <template_raw.sms> <output.sms> --mt raw
               --tiles tiles.bin --palette palette.bin --tilemap map.bin
               [--sprite-palette sprite_palette.bin]
               [--strips strips.bin] [--lock-y] [--anims animations.bin]

--sprite-palette fills CRAM 16-31, used by nametable entries with the
palette-select bit (bit 11) set; omitted, those entries render black.
--strips is a strip table, either version (PARALLAX.md section 5): the
viewer scrolls the screen's strips each their own way, the window locked at
the top of the map. It is checked as GSL_stripsInit checks it (strip_table
below), limits and all.
--lock-y keeps the window at the top without strips (a map padded below to
the viewer's minimum height, say).
--anims is an animation table (ANIMATION.md section 3): the viewer plays its
tile and palette animations, the tiles loaded at tile 0 (data version 4). It
is checked as GSL_animInit checks it (anim_table below).
"""

import argparse, sys

BANK2_OFFSET     = 0x8000          # metatile definitions
BANK3_OFFSET     = 0xC000          # descriptor + palettes + tiles + scrolltable [+ strips] [+ animations]
BANK_SIZE        = 16384
DATA_VERSION     = 3               # v3: v2 + descriptor flags (byte 8) and the strip table
DATA_VERSION_ANIMATIONS = 4        # v4: v3 + the animation table
FLAG_STRIPS      = 0x01            # a strip table follows the scrolltable (raw: the tiles)
FLAG_LOCK_Y      = 0x02            # the window stays at the top of the map
FLAG_ANIMATIONS  = 0x04            # an animation table follows (the strip table, or the map data)
TILES_MAX        = 14336           # 448 tiles (VRAM up to the nametable)
SCROLLTABLE_MAX  = 4109            # 13-byte header + 4096 cells (viewer RAM copy)
MIN_MAP = {2: (17, 14), 4: (9, 7), 8: (5, 4)}     # min metatiles (w, h) per size
BYTES_PER_DEF = {2: 8, 4: 32, 8: 128}

# strip tables (GSXStrips.h)
STRIPS_V2        = 0xF2            # a version 2 table's first byte
STRIPS_MAX       = {1: 8, 2: 16}   # strips in a table, by version
STRIP_MODE, STRIP_GRADIENT, STRIP_WAVE, STRIP_HALF, STRIP_TAPER = 0x03, 0x04, 0x08, 0x10, 0x20
STRIP_COLORS     = 0x40
COLORS_TWO       = 0x80            # with an entry: only the first two colours of the line change
COLOR_LINES      = 11              # lines of colours a strip has at the most, three colours each
COLORS_ROOM      = 240             # bytes of RAM for all of them
CUT_FIRST        = 4               # the first line colours can change on
IRQS_MAX         = 128             # line interrupts a frame: one per line the scroll changes on
GRADIENTS_MAX    = 8
WAVES_MAX        = 2
WAVE_MAX_PX      = 31
WAVE_ROOM        = 512             # bytes of RAM for the waves...
WAVE_PX          = 256             # ...of which a plain one's px take these
TAPER_VALUES_MAX = 127
SCREEN_LINES     = 192
SCREEN_ROWS      = 24

# animation tables (GSXAnim.h)
ANIM_VERSION     = 0xA1
ANIM_TILE_MAX    = 16              # tile animations a table holds
ANIM_PALETTE_MAX = 8               # palette animations
ANIM_TILES_MAX   = 64              # tiles all its tile animations drive
ANIM_ENTRIES_MAX = 16              # palette entries one palette animation drives
ANIM_FLAGS       = 0x07            # ONCE, BY_GAME, SHOWN

def fail(msg): sys.exit(f"error: {msg}")

def word(b, o): return b[o] | (b[o+1] << 8)

def taper_room(top, bottom, values):
    """The bytes of the waves' RAM a tapered wave takes: 69, its values, and
    twice the px each one reaches. Worked out as GSL_stripsInit does, integer
    for integer: a height in 2048ths of 127 px, and 7 bits more from value to
    value."""
    w0, w1 = (top * 2048 + 63) // 127, (bottom * 2048 + 63) // 127
    step = (abs(w1 - w0) * 128) // (values - 1)
    if w1 < w0: step = -step
    room, w = 69 + values, w0 * 128 + 64
    for i in range(values):
        height = w1 if i == values - 1 else w >> 7
        room += 2 * (((height * 127 >> 8) + 4) >> 3)
        w += step
    return room

def strip_table(t):
    """Strip table t checked as GSL_stripsInit checks it, in its order:
    (None, strips) if it takes it, else (what is wrong, None). An editor
    should refuse the same tables."""
    if len(t) < 2: return "strip table: too short", None
    v = 2 if t[0] == STRIPS_V2 else 1
    i = 2 if v == 2 else 1
    n = t[i - 1]
    if not 1 <= n <= STRIPS_MAX[v]: return f"strip table: 1 to {STRIPS_MAX[v]} strips (version {v})", None
    strips, waves = [], 0
    for k in range(n):
        if len(t) < i + 4: return "strip table: shorter than its strips", None
        if v == 1 and t[i] >= SCREEN_ROWS: return "strip table: a row past the screen", None
        line = t[i] if v == 2 else t[i] * 8
        flags = t[i + 1]
        i += 4
        if (line != 0) if k == 0 else (line <= strips[-1][0] or line >= SCREEN_LINES):
            return "strip table: lines must start at 0 and go down the screen", None
        known = STRIP_MODE | STRIP_GRADIENT | STRIP_WAVE | STRIP_HALF | STRIP_TAPER | STRIP_COLORS \
            if v == 2 else STRIP_MODE
        if flags & STRIP_MODE == 3 or flags & ~known & 0xFF:
            return "strip table: modes are 0, 1 and 2, and a flag that doesn't exist", None
        if flags & (STRIP_TAPER | STRIP_WAVE) == STRIP_TAPER:
            return "strip table: a strip tapered with no wave", None
        if flags & STRIP_GRADIENT:
            i += 2
        wave = None
        if flags & STRIP_WAVE:
            size = 5 if flags & STRIP_TAPER else 4
            if len(t) < i + size: return "strip table: shorter than its strips", None
            wave = (t[i], t[i + 4] if flags & STRIP_TAPER else t[i], t[i + 1])
            if not 1 <= max(wave[:2]) <= WAVE_MAX_PX or wave[2] < 2:
                return f"strip table: a wave of 1 to {WAVE_MAX_PX} px, 2 lines long or more", None
            if waves == WAVES_MAX: return f"strip table: {WAVES_MAX} waves at the most", None
            waves += 1
            i += size
        colors = 0
        if flags & STRIP_COLORS:
            if len(t) < i + 1 or len(t) < i + 1 + 4 * t[i]: return "strip table: shorter than its strips", None
            colors = t[i]
            if k and not strips[0][3]:
                return "strip table: colours need the top strip to have those the others change", None
            if k and line < CUT_FIRST:
                return f"strip table: colours change from line {CUT_FIRST} on", None
            if not 1 <= colors <= COLOR_LINES:
                return f"strip table: 1 to {COLOR_LINES} lines of colours", None
            for e in t[i + 1:i + 1 + 4 * colors:4]:
                if e & 0x60 or e & 0x1F > 29 or e & COLORS_TWO and (colors > 1 or not k):
                    return "strip table: a line of colours is of entries 0-29 and the two after, or, by itself " \
                           "and below the top strip, of two", None
            i += 1 + 4 * colors
        strips.append((line, flags, wave, colors))
    if len(t) != i: return "strip table: its size does not match its strips", None
    irqs = gradients = room = 0
    for k, (line, flags, wave, _) in enumerate(strips):
        end = strips[k + 1][0] if k + 1 < n else SCREEN_LINES
        per_line = flags & (STRIP_GRADIENT | STRIP_WAVE)
        step = (2 if flags & STRIP_HALF else 1) if per_line else end - line
        values = len(range(line, end, step))
        irqs += values - (1 if line == 0 else 0)
        if flags & STRIP_GRADIENT and values >= 2:
            gradients += 1
        if wave and not flags & STRIP_TAPER:
            room += WAVE_PX
        elif wave and values > TAPER_VALUES_MAX:
            return f"strip table: a tapered wave of {values} values, {TAPER_VALUES_MAX} at the most", None
        elif wave and values >= 2:
            room += taper_room(wave[0], wave[1], values)
    if irqs > IRQS_MAX: return f"strip table: {irqs} line interrupts, {IRQS_MAX} at the most", None
    if gradients > GRADIENTS_MAX: return f"strip table: {GRADIENTS_MAX} gradients at the most", None
    if room > WAVE_ROOM: return f"strip table: its waves take {room} bytes of RAM, {WAVE_ROOM} at the most", None
    cuts = [(line, colors) for line, _, _, colors in strips[1:] if colors]
    room = 1 + 4 * strips[0][3]
    for k, (line, colors) in enumerate(cuts):
        end = cuts[k + 1][0] if k + 1 < len(cuts) else SCREEN_LINES
        if line + colors > end:
            return f"strip table: the {colors} lines of colours of the strip on line {line} run into line {end}", None
        # a cut on the line after this one's last, or on the next, goes on from it: a line between takes room too
        joins = k + 1 < len(cuts) and end < line + colors + 2
        room += 5 * (end - line if joins else colors) + 1
        if room > COLORS_ROOM: return f"strip table: its colours take over {COLORS_ROOM} bytes of RAM", None
        room -= joins
    return None, n

def anim_table(t):
    """An animation table checked as GSL_animInit checks it, in its order ->
    (what is wrong, or None; its animations). What GSL_animInit can't see is
    wrong too: anything past the table's end - an animation, a step, a frame,
    a list of runs - runs outside an animation's tiles, entries past CRAM."""
    if len(t) < 4 or t[0] != ANIM_VERSION: return "animation table: not version 1 (0xA1)", 0
    tiles, palettes = t[1], t[2]
    if tiles > ANIM_TILE_MAX or palettes > ANIM_PALETTE_MAX:
        return f"animation table: {tiles} tile and {palettes} palette animations " \
               f"(at most {ANIM_TILE_MAX} and {ANIM_PALETTE_MAX})", 0
    if len(t) < 4 + 2 * (tiles + palettes): return "animation table: cut short", 0
    count = 0
    for i in range(tiles + palettes):
        e = word(t, 4 + 2 * i)
        if e + 5 > len(t): return f"animation table: animation {i} past its end", 0
        flags, n, steps = t[e], t[e + 2], t[e + 3]
        if flags & ~ANIM_FLAGS or not n or not steps:
            return f"animation table: animation {i}: unknown flags, or no tiles, entries or steps", 0
        if i < tiles:
            if n > ANIM_TILES_MAX: return f"animation table: animation {i}: {n} tiles", 0
            count += n
            first, size = e + 6 + 2 * n, 5
        else:
            runs = t[e + 4]
            if n > ANIM_ENTRIES_MAX or not runs or runs > n or e + 5 + 2 * runs > len(t) or \
                    sum(t[e + 6 + 2 * k] for k in range(runs)) != n:
                return f"animation table: animation {i}: entries and runs that don't add up", 0
            if any(t[e + 5 + 2 * k] + t[e + 6 + 2 * k] > 32 for k in range(runs)):
                return f"animation table: animation {i}: entries past the palettes", 0
            first, size = e + 5 + 2 * runs, 3
        if first + size * steps > len(t): return f"animation table: animation {i} past its end", 0
        if any(t[first + size * k] == 0 for k in range(steps)):
            return f"animation table: animation {i}: a step of 0 ticks", 0
        frame = 32 * n if i < tiles else n
        if any(word(t, first + size * k + 1) + frame > len(t) for k in range(steps)):
            return f"animation table: animation {i}: a frame past its end", 0
        if i < tiles:
            for r in [word(t, e + 4 + 2 * n)] + [word(t, first + size * k + 3) for k in range(steps)]:
                if r >= len(t) or r + 1 + 2 * t[r] > len(t):
                    return f"animation table: animation {i}: runs past its end", 0
                if any(not t[r + 2 + 2 * j] or t[r + 1 + 2 * j] + t[r + 2 + 2 * j] > n for j in range(t[r])):
                    return f"animation table: animation {i}: runs outside its tiles", 0
    if count > ANIM_TILES_MAX:
        return f"animation table: {count} tiles in all (at most {ANIM_TILES_MAX})", 0
    return None, tiles + palettes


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
p.add_argument('--anims')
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
anims = open(a.anims, 'rb').read() if a.anims else b''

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
    wrong, strip_count = strip_table(strips)
    if wrong: fail(wrong)

if a.anims:
    wrong, anim_count = anim_table(anims)
    if wrong: fail(wrong)

if raw:
    bank2_blob = open(a.tilemap, 'rb').read()
    if len(bank2_blob) < 4 + 2: fail("tilemap too short")
    W, H = word(bank2_blob, 0), word(bank2_blob, 2)
    if 4 + W * H * 2 != len(bank2_blob): fail("inconsistent tilemap header")
    if len(bank2_blob) > BANK_SIZE: fail("tilemap too big (max 8190 entries)")
    if W < 32 or H < 24: fail("map smaller than one screen (min 32x24 tiles)")
    bank3_extra = strips + anims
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
    bank2_blob, bank3_extra = defs, st + strips + anims

if 48 + len(tiles) + len(bank3_extra) > BANK_SIZE:
    fail("tiles + scrolltable + strip table + animation table exceed the 16 KiB data bank")

# ---- patching: clear both banks, then write the blobs ----

rom[BANK2_OFFSET:BANK2_OFFSET + BANK_SIZE] = bytes(BANK_SIZE)
rom[BANK3_OFFSET:BANK3_OFFSET + BANK_SIZE] = bytes(BANK_SIZE)

rom[BANK2_OFFSET:BANK2_OFFSET + len(bank2_blob)] = bank2_blob

flags = (FLAG_STRIPS if a.strips else 0) | (FLAG_LOCK_Y if a.lock_y else 0) | (FLAG_ANIMATIONS if a.anims else 0)
version = DATA_VERSION_ANIMATIONS if a.anims else DATA_VERSION
desc = b'GSXV' + bytes((version, mt, len(tiles) & 0xFF, len(tiles) >> 8, flags)) + bytes(7)
rom[BANK3_OFFSET:BANK3_OFFSET + 16] = desc
rom[BANK3_OFFSET + 0x10:BANK3_OFFSET + 0x20] = palette
rom[BANK3_OFFSET + 0x20:BANK3_OFFSET + 0x30] = sprite_palette
rom[BANK3_OFFSET + 0x30:BANK3_OFFSET + 0x30 + len(tiles)] = tiles
o = BANK3_OFFSET + 0x30 + len(tiles)
rom[o:o + len(bank3_extra)] = bank3_extra

# (no checksum fixup needed: the header declares a 32 KiB checksum range,
#  which the patched banks do not touch)

open(a.output, 'wb').write(rom)
extra = (f", {strip_count} strips" if a.strips else "") + (f", {anim_count} animations" if a.anims else "")
if raw:
    print(f"OK: {a.output} ({W}x{H} raw tiles, {len(tiles)//32} tile patterns{extra})")
else:
    print(f"OK: {a.output} ({word(st,2)}x{word(st,4)} metatiles, "
          f"{len(tiles)//32} tiles, {len(defs)//B} definitions{extra})")
