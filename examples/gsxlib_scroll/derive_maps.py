#!/usr/bin/env python3
"""Derive the GSXLib test maps for the gsxlib_scroll example.

Reads the 2x2 (GSLib format) map of the gslib_scroll example and produces
the same map as 2x2, 4x4 and 8x8 GSXLib data (see GSXLib/FORMATS.md), by
grouping blocks of 2x2 metatiles into bigger definitions:

    64x36 metatiles of 16px  ->  32x18 of 32px  ->  16x9 of 64px

Before writing the files, the three maps are rendered to a full tile grid
and compared: the three variants are guaranteed to describe the exact same
128x72 tile background, so any visual difference between the three ROMs is
an engine bug, not a data artifact.

Outputs: assets.c (tiles+palette), map_mt2.c, map_mt4.c, map_mt8.c, assets.h
"""

import re, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'gslib_scroll', 'assets.c')

# ---------- parse the C arrays of the gslib_scroll example ----------

def parse_arrays(path):
    with open(path) as f:
        text = f.read()
    arrays = {}
    for m in re.finditer(r'const unsigned char (\w+)\[\d+\] = \{(.*?)\};', text, re.S):
        name, body = m.groups()
        arrays[name] = bytes(int(t, 16) for t in re.findall(r'0x([0-9a-fA-F]{2})', body))
    return arrays

arrays = parse_arrays(SRC)
tiles = arrays['background_tiles']
palette = arrays['background_palette']
st2 = arrays['scrolltable']
defs2_raw = arrays['metatiles']

# ---------- decode the 2x2 source data ----------

def rd_word(b, o): return b[o] | (b[o+1] << 8)

W2, H2 = rd_word(st2, 2), rd_word(st2, 4)
assert rd_word(st2, 0) == W2 * H2 == len(st2) - 13
body2 = st2[13:]

ROT = {2: 3, 4: 5, 8: 7}
def pack(idx, n):   r = ROT[n]; return ((idx << r) | (idx >> (8 - r))) & 0xFF
def unpack(b, n):   r = ROT[n]; return ((b >> r) | (b << (8 - r))) & 0xFF

# map of definition *indices* (unpacked), row-major
idx_map = [[unpack(body2[y * W2 + x], 2) for x in range(W2)] for y in range(H2)]

# 2x2 definitions: index -> 2x2 grid of 2-byte nametable entries
n_defs2 = rd_word(defs2_raw, 0) // 8
def def2_entry(idx, row, col):
    o = idx * 8 + row * 4 + col * 2
    return defs2_raw[o] | (defs2_raw[o+1] << 8)

# ---------- group NxN blocks of 2x2 metatiles into 2N*2N-tile definitions ----------

def derive(group):           # group: 2 -> 4x4 metatiles, 4 -> 8x8 metatiles
    n = group * 2            # resulting metatile size, in tiles per side
    W, H = W2 // group, H2 // group
    combos, table, cells = {}, [None], []   # table[0] reserved for the header
    for gy in range(H):
        row = []
        for gx in range(W):
            block = tuple(idx_map[gy*group + by][gx*group + bx]
                          for by in range(group) for bx in range(group))
            if block not in combos:
                combos[block] = len(table)
                # build the definition: n x n nametable entries, row-major
                entries = []
                for ty in range(n):
                    for tx in range(n):
                        sub = block[(ty//2)*group + (tx//2)]
                        entries.append(def2_entry(sub, ty & 1, tx & 1))
                table.append(entries)
            row.append(combos[block])
        cells.append(row)
    return n, W, H, table, cells

def build_blob(n, W, H, table, cells):
    B = n * n * 2                       # bytes per definition
    px = n * 8                          # metatile size in pixels
    size_code = {2: 1, 4: 2, 8: 3}[n]
    # scrolltable: 13-byte header + packed cells
    st = bytearray()
    for w in (W*H, W, H, W*px, H*px, W * (216 // px)):
        st += bytes((w & 0xFF, w >> 8))
    st.append(size_code)
    for row in cells:
        st += bytes(pack(i, n) for i in row)
    # definitions table: entry #0 is the header, padded to B bytes
    defs = bytearray()
    tbl_size = len(table) * B
    defs += bytes((tbl_size & 0xFF, tbl_size >> 8, 0, 0))   # size, reserved, collision count
    defs += bytes(B - 4)
    for entries in table[1:]:
        for e in entries:
            defs += bytes((e & 0xFF, e >> 8))
    return bytes(st), bytes(defs)

variants = {}
# MT2: the source data itself (already packed, OptionByte already 0x01)
variants[2] = (st2, defs2_raw, W2, H2)

for group, cap in ((2, 256), (4, 128)):
    n, W, H, table, cells = derive(group)
    assert len(table) <= cap, f"MT{n}: {len(table)} definitions exceed the cap of {cap}"
    st, defs = build_blob(n, W, H, table, cells)
    variants[n] = (st, defs, W, H)
    print(f"MT{n}: map {W}x{H}, {len(table)-1} definitions (+header), "
          f"scrolltable {len(st)} bytes, table {len(defs)} bytes")

# ---------- logical parity check: the three variants must draw the same tiles ----------

def render(n, st, defs):
    W, H = rd_word(st, 2), rd_word(st, 4)
    body, B, tn = st[13:], n*n*2, n
    grid = []
    for y in range(H * tn):
        row = []
        for x in range(W * tn):
            idx = unpack(body[(y//tn) * W + (x//tn)], n)
            o = idx * B + (y % tn) * tn * 2 + (x % tn) * 2
            row.append(defs[o] | (defs[o+1] << 8))
        grid.append(row)
    return grid

ref = render(2, *variants[2][:2])
for n in (4, 8):
    assert render(n, *variants[n][:2]) == ref, f"MT{n} renders a different background!"
print(f"parity check OK: the three variants describe the same "
      f"{len(ref[0])}x{len(ref)} tile background")

# ---------- emit the C files ----------

def c_array(name, data, per_line=16):
    lines = [f"const unsigned char {name}[{len(data)}] = {{"]
    for i in range(0, len(data), per_line):
        chunk = ', '.join(f'0x{b:02x}' for b in data[i:i + per_line])
        sep = ',' if i + per_line < len(data) else ''
        lines.append(f"  {chunk}{sep}")
    lines.append("};")
    return '\n'.join(lines)

NOTE = ("/* generated by derive_maps.py - do not edit\n"
        "   (data derived from Psidum's original GSLib example resources) */\n\n")

with open(os.path.join(HERE, 'assets.c'), 'w', newline='\n') as f:
    f.write(NOTE)
    f.write(c_array('background_tiles', tiles) + '\n\n')
    f.write(c_array('background_palette', palette) + '\n')

for n in (2, 4, 8):
    st, defs = variants[n][:2]
    with open(os.path.join(HERE, f'map_mt{n}.c'), 'w', newline='\n') as f:
        f.write(NOTE)
        f.write(f"/* {n//1}x{n} tile metatiles ({n*8}x{n*8} px), GSXLib MT{n} format */\n\n")
        f.write(c_array('scrolltable', st) + '\n\n')
        f.write(c_array('metatiles', defs) + '\n')

with open(os.path.join(HERE, 'assets.h'), 'w', newline='\n') as f:
    f.write("/* generated by derive_maps.py - do not edit */\n\n"
            "#ifndef ASSETS_H_\n#define ASSETS_H_\n\n"
            f"extern const unsigned char background_tiles[{len(tiles)}];\n"
            f"#define background_tiles_size {len(tiles)}\n\n"
            f"extern const unsigned char background_palette[{len(palette)}];\n\n"
            "/* provided by the map_mtN.c matching the linked GSXLib variant */\n"
            "extern const unsigned char scrolltable[];\n"
            "extern const unsigned char metatiles[];\n\n"
            "#endif /* ASSETS_H_ */\n")

print("assets.c, assets.h and map_mt{2,4,8}.c written")
