"""Draws the example's stage and sprites, and writes them as C: stage.c.

A picture of 256 x 192 px in seven colours - three bands of sky, each with
its clouds, over an aqueduct with hills behind it - cut into tiles and 16 x
16 metatiles, and the map: the picture five times over. Every row of it
repeats every 256 px, as the rows of any strip that doesn't move exactly as
the playfield does must (PARALLAX.md section 3): the sky's bands, and what
the water's wave sways.

    python make_stage.py [preview.png [level]]

With a name, it also writes there what the screen looks like with the water
on that line (main.c's strips and their colours, but for the waves).
"""
import math
import os
import struct
import sys
import zlib

W, H, TIMES = 256, 192, 5
SKY, CLOUD, LIGHT, STONE, DARK, VINE = 1, 2, 3, 4, 5, 6     # palette entries

pic = [[SKY] * W for _ in range(H)]


def put(x, y, c):
    if 0 <= y < H:
        pic[y][x % W] = c


def rect(x, y, w, h, c):
    for j in range(y, y + h):
        for i in range(x, x + w):
            put(i, j, c)


def cloud(x, bottom, bumps):
    """bumps: (from x, radius), half circles on a flat bottom line"""
    for dx, r in bumps:
        for i in range(-r, r + 1):
            for j in range(int(math.sqrt(r * r - i * i) * .8)):
                put(x + dx + i, bottom - j, CLOUD)


# ---- the sky: three bands of 24 px, no cloud across two of them ------------
for x, y in ((18, 5), (47, 13), (90, 4), (121, 17), (163, 8), (199, 15), (236, 6), (74, 20), (142, 10), (221, 19)):
    put(x, y, CLOUD)
    put(x + 1, y, CLOUD)
for x, y, w in ((22, 18, 34), (104, 11, 26), (178, 20, 40)):
    rect(x, y, w, 2, CLOUD)
    rect(x + 6, y - 1, w - 14, 1, CLOUD)
for x, bumps in ((20, ((0, 5), (9, 9), (21, 6))), (96, ((0, 6), (11, 11), (25, 8), (35, 4))),
                 (190, ((0, 7), (12, 10), (24, 5)))):
    cloud(x, 24 + 18, bumps)
for x, bumps in ((4, ((0, 8), (15, 14), (33, 10), (46, 6))), (112, ((0, 6), (12, 12), (28, 16), (46, 11), (60, 6))),
                 (204, ((0, 9), (15, 13), (30, 8)))):
    cloud(x, 48 + 23, bumps)

# ---- the playfield: hills behind, and the aqueduct ------------------------
DECK, SPRING, FLOOR = 72, 120, 176
for x in range(W):
    top = 146 + 9 * math.sin(2 * math.pi * x / 128) + 5 * math.sin(2 * math.pi * x / 64 + 1)
    rect(x, int(top), 1, FLOOR - int(top), CLOUD)


def bricks(x, y, w, h, shift=0):
    """courses of 8 px, each stone 16 px wide, light on top and left"""
    for j in range(h):
        for i in range(w):
            course, row = divmod(j, 8)
            col = (i + shift + 8 * (course & 1)) % 16
            c = DARK if row == 7 or col == 15 else LIGHT if row == 0 or col == 0 else STONE
            put(x + i, y + j, c)


for k in range(4):
    left = 64 * k
    # the arch: stone but for the opening, 48 px wide, round on top
    for y in range(DECK + 16, SPRING):
        for x in range(64):
            d = math.hypot(x - 39.5, y - SPRING)
            if x < 16 or d >= 24:
                course, row = divmod(y - DECK, 8)
                col = (x + 8 * (course & 1)) % 16
                c = DARK if row == 7 or col == 15 else LIGHT if row == 0 or col == 0 else STONE
                if 16 <= x and d < 28:
                    c = LIGHT if d < 26.5 else DARK     # its rim
                put(left + x, y, c)
    bricks(left, SPRING, 16, FLOOR - SPRING)
    rect(left - 2, SPRING, 20, 4, LIGHT)                # the capital
    rect(left - 2, SPRING + 4, 20, 1, DARK)
    rect(left - 2, FLOOR - 5, 20, 5, STONE)             # the foot
    rect(left - 2, FLOOR - 5, 20, 1, LIGHT)
bricks(0, DECK, W, 16)
rect(0, DECK, W, 2, LIGHT)
bricks(0, FLOOR, W, 16)
rect(0, FLOOR, W, 1, LIGHT)
# steps up to a plank between two pillars, and a flag on another
bricks(80, 160, 16, 16)
bricks(112, 160, 16, 16)
bricks(112, 144, 16, 16)
rect(208, 140, 48, 5, VINE)
rect(208, 140, 48, 1, LIGHT)
rect(208, 144, 48, 1, DARK)
for x, length in ((22, 20), (28, 34), (33, 14), (150, 28), (155, 16), (186, 38), (181, 22), (90, 12), (117, 24)):
    top = DECK + 16
    for j in range(length):
        put(x + (1 if (j >> 2) & 1 else 0), top + j, VINE)
        if j % 6 == 3:
            put(x - 1 + (j // 6 % 2) * 3, top + j, VINE)
            put(x - 1 + (j // 6 % 2) * 3, top + j + 1, VINE)

# ---- the sprites, in the sprite palette's 1 to 3 --------------------------
CRATE = """
3333333333333333
3111111111111113
3122222222222213
3123333333333213
3123122222213213
3123212222123213
3123221221223213
3123222112223213
3123222112223213
3123221221223213
3123212222123213
3123122222213213
3123333333333213
3122222222222213
3222222222222223
3333333333333333
"""
FISH = """
.......3333.....
33...33111133...
313331111112233.
.31111111111313.
.32222222222223.
3233322222222.33
33...33222233...
.......3333.....
"""


def cells(rows):
    """a drawing's 8 x 8 cells, left to right and down"""
    rows = [[0 if c == '.' else int(c) for c in r] for r in rows.split()]
    return [tuple(tuple(r[x:x + 8]) for r in rows[y:y + 8])
            for y in range(0, len(rows), 8) for x in range(0, len(rows[0]), 8)]


# ---- tiles, metatiles, map ------------------------------------------------
def planar(cell):
    return [sum((c >> plane & 1) << (7 - x) for x, c in enumerate(row)) for row in cell for plane in range(4)]


tiles, names, metas, metamap = [], {}, [], []


def entry(cell):
    """the nametable entry of a cell: a tile there already, flipped or not, or a new one"""
    for flip in range(4):
        look = tuple(r[::-1] if flip & 1 else r for r in (cell[::-1] if flip & 2 else cell))
        if look in names:
            return names[look] | flip << 9
    names[cell] = len(tiles)
    tiles.append(cell)
    return names[cell]


for my in range(H // 16):
    for mx in range(W // 16):
        m = tuple(entry(tuple(tuple(pic[16 * my + 8 * j + y][16 * mx + 8 * i:16 * mx + 8 * i + 8]) for y in range(8)))
                  for j in range(2) for i in range(2))
        if m not in metas:
            metas.append(m)
        metamap.append(metas.index(m) + 1)

sprites = cells(CRATE) + cells(FISH)
assert len(tiles) <= 256 and len(metas) < 256


def word(v):
    return [v & 255, v >> 8]


def pack(i):
    return ((i << 3) | (i >> 5)) & 255          # FORMATS.md section 1


mw, mh = W // 16 * TIMES, H // 16
body = [pack(metamap[y * (W // 16) + x % (W // 16)]) for y in range(mh) for x in range(mw)]
scrolltable = word(mw * mh) + word(mw) + word(mh) + word(W * TIMES) + word(H) + word(mw * 13) + [1] + body
metatiles = word(8 * (len(metas) + 1)) + [0] * 6 + [b for m in metas for e in m for b in word(e)]


def c_array(name, data):
    rows = ['  ' + ', '.join('0x%02X' % b for b in data[i:i + 16]) for i in range(0, len(data), 16)]
    return 'const unsigned char %s[%d] = {\n%s};\n' % (name, len(data), ',\n'.join(rows))


here = os.path.dirname(os.path.abspath(__file__))
arrays = [('stage_tiles', [b for t in tiles for b in planar(t)]), ('stage_metatiles', metatiles),
          ('stage_map', scrolltable), ('sprite_tiles', [b for t in sprites for b in planar(t)])]
with open(os.path.join(here, 'stage.c'), 'w', newline='\n') as f:
    f.write('/* made by make_stage.py: the picture, %d tiles and %d metatiles, and the sprites */\n\n#include "stage.h"\n'
            % (len(tiles), len(metas)))
    for name, data in arrays:
        f.write('\n' + c_array(name, data))
with open(os.path.join(here, 'stage.h'), 'w', newline='\n') as f:
    f.write('/* made by make_stage.py */\n\n')
    for name, data in arrays:
        f.write('extern const unsigned char %s[%d];\n' % (name, len(data)))
    f.write('\n/* the sprites\' tiles, from sprite_tiles\' first: a crate 2 x 2, a fish 2 x 1 */\n'
            '#define CRATE_TILE  0\n#define FISH_TILE   %d\n' % len(cells(CRATE)))
print('%d tiles, %d metatiles, %d bytes' % (len(tiles), len(metas), sum(len(d) for _, d in arrays)))


# ---- the preview: the strips' colours, as main.c has them -----------------
def rgb(c):
    return tuple(85 * (c >> s & 3) for s in (0, 2, 4))


def preview(path, level):
    top = [0, 0x10, 0x21, 0x2F, 0x1A, 0x06, 0x08]
    strips = [(0, []), (24, [(1, 0x21), (2, 0x26)]), (48, [(1, 0x26), (2, 0x2B)]), (72, [(1, 0x1B), (2, 0x07)]),
              (level, [(1, 0x3F), (2, 0x3F), (3, 0x3F)]), (level + 1, [(4, 0x3F), (5, 0x3F), (6, 0x3F)]),
              (level + 2, [(1, 0x34), (2, 0x20), (3, 0x39)]), (level + 3, [(4, 0x24), (5, 0x10), (6, 0x28)])]
    pal, raw = list(top), b''
    for y in range(H):
        for line, changes in strips:
            if line == y:
                for e, c in changes:
                    pal[e] = c
        row = b'\0' + b''.join(bytes(rgb(pal[c])) * 3 for c in pic[y])
        raw += row * 3
    chunk = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 3 * W, 3 * H, 8, 2, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


if len(sys.argv) > 1:
    preview(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 150)
