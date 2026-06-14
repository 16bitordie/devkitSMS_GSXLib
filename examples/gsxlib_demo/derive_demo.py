#!/usr/bin/env python3
"""Derive the 4x4 (32x32 px) GSXLib data for the gsxlib_demo example from
the 2x2 (GSLib) data of the gslib_demo example.

The interesting part: the gameplay granularity stays at 16x16 px (one
*quadrant* of a 4x4 metatile), so this script generates:

 - the 4x4 map + definitions (grouping 2x2 blocks of the original metatiles)
 - the *destruction closure*: cutting a tree inside a 4x4 metatile replaces
   it with another definition where only that quadrant changed, so every
   reachable combination of destroyed quadrants becomes a definition
 - a properties LUT with one walkability bit and one dungeon-entrance bit
   PER QUADRANT (low nibble = walkable, high nibble = entrance)
 - per-quadrant destruction LUTs (destructionLUT[quadrant][packedId])
 - the scripted triggers translated to 4x4 cells (the fence/bridge effects
   modify quadrants of cells, so their target definitions join the closure)

A final parity check renders the 2x2 and 4x4 maps to the full 128x128 tile
grid and asserts they are identical.

Outputs: assets/scrolltable.bin, assets/metatiles.bin (the other asset
binaries are copied verbatim from gslib_demo), generated_luts.c, resources.c
"""

import os, re, shutil, sys
from collections import deque

HERE = os.path.dirname(os.path.abspath(__file__))
SRCDIR = os.path.join(HERE, '..', 'gslib_demo')

# ---------- the 2x2 gameplay rules of the original demo (packed 2x2 IDs) ----------

DESTROY2 = {17: 56, 144: 176, 120: 169, 145: 169}   # tree->stump, cactus->sand, tombstones->plain
ENTRANCE2 = 32                                      # dungeon entrance
TRIGGERS2 = [                                       # activator sub -> effects (tx2, ty2, new sub)
    (120, ((28, 51, 89), (29, 51, 89))),                      # fence -> grass
    (145, ((28, 43, 16), (28, 44, 16), (28, 45, 16))),        # water -> bridge
]

# crop of the original 64x64 map (in 2x2 cells, even values): the original
# map needs >255 4x4 definitions, so we keep the region that contains
# everything that is actually reachable/used by the gameplay
CROP_X, CROP_Y, CROP_W, CROP_H = 24, 40, 40, 24
PLAYER_START = (904 - CROP_X*16, 928 - CROP_Y*16)
WINDOW_START = (768 - CROP_X*16, 832 - CROP_Y*16)

# ---------- load the source data ----------

def rd_word(b, o): return b[o] | (b[o+1] << 8)

with open(os.path.join(SRCDIR, 'assets', 'scrolltable.bin'), 'rb') as f:
    st2 = f.read()
with open(os.path.join(SRCDIR, 'assets', 'metatiles.bin'), 'rb') as f:
    defs2_raw = f.read()
with open(os.path.join(SRCDIR, 'resources.c')) as f:
    res_src = f.read()

m = re.search(r'metatilesMetaLUT\[\]\s*=\s*\{(.*?)\};', res_src, re.S)
walk2 = [int(t, 16) for t in re.findall(r'0x([0-9a-fA-F]+)', m.group(1))]
assert len(walk2) == 256

W2, H2 = rd_word(st2, 2), rd_word(st2, 4)
assert rd_word(st2, 0) == W2 * H2 == len(st2) - 13
body2_full = st2[13:]
# apply the crop
body2 = bytes(body2_full[(CROP_Y+y)*W2 + CROP_X + x] for y in range(CROP_H) for x in range(CROP_W))
W2, H2 = CROP_W, CROP_H
TRIGGERS2 = [(a, tuple((tx-CROP_X, ty-CROP_Y, ns) for tx,ty,ns in eff)) for a,eff in TRIGGERS2]
for a,eff in TRIGGERS2:
    for tx,ty,ns in eff: assert 0 <= tx < W2 and 0 <= ty < H2

def pack4(i):  return ((i << 5) | (i >> 3)) & 0xFF
def unpack2(b): return ((b >> 3) | (b << 5)) & 0xFF

def def2_bytes(packed_sub):
    i = unpack2(packed_sub)
    return defs2_raw[i*8:(i+1)*8]

# ---------- group 2x2 blocks into 4x4 definitions ----------

W4, H4 = W2 // 2, H2 // 2
combos, table = {}, [None]          # table[0] reserved for the header; defs are sub-tuples (TL,TR,BL,BR)

def def_id(block):
    if block not in combos:
        combos[block] = len(table)
        table.append(block)
    return combos[block]

cells = [[def_id((body2[(2*gy)*W2 + 2*gx],     body2[(2*gy)*W2 + 2*gx + 1],
                  body2[(2*gy+1)*W2 + 2*gx], body2[(2*gy+1)*W2 + 2*gx + 1]))
          for gx in range(W4)] for gy in range(H4)]
n_map_defs = len(table) - 1

# ---------- trigger translation to 4x4 space (targets must exist as defs) ----------

trigger_specs = []
for activator2, effects in TRIGGERS2:
    # group the 2x2-space effects by target 4x4 cell
    per_cell = {}
    for tx2, ty2, new_sub in effects:
        per_cell.setdefault((tx2 // 2, ty2 // 2), []).append(((ty2 & 1) * 2 + (tx2 & 1), new_sub))
    cell_effects = []
    for (cx, cy), quads in sorted(per_cell.items()):
        block = list(table[cells[cy][cx]])
        for q, new_sub in quads:
            assert block[q] not in DESTROY2, "trigger target overlaps a destructible quadrant"
            block[q] = new_sub
        cell_effects.append((cx, cy, tuple(block)))
    trigger_specs.append((activator2, cell_effects))
n_after_triggers = len(table) - 1 + sum(1 for _, ce in trigger_specs for c in ce if c[2] not in combos)
for _, cell_effects in trigger_specs:
    for cx, cy, block in cell_effects:
        def_id(block)

# ---------- destruction closure (over map defs AND trigger targets) ----------

work = deque(table[1:])
while work:
    block = work.popleft()
    for q in range(4):
        if block[q] in DESTROY2:
            nb = list(block); nb[q] = DESTROY2[block[q]]; nb = tuple(nb)
            if nb not in combos:
                combos[nb] = len(table)
                table.append(nb)
                work.append(nb)
n_defs = len(table) - 1

# one trigger entry per (definition, quadrant) holding the activator sub,
# enumerated over the FINAL table (closure variants can contain tombstones too)
triggers4 = []
for activator2, cell_effects in trigger_specs:
    effects_ids = [(cx, cy, combos[block]) for cx, cy, block in cell_effects]
    pairs = sorted({(i, q) for i, b in enumerate(table) if b and activator2 in b
                    for q in range(4) if b[q] == activator2})
    for i, q in pairs:
        triggers4.append((i, q, effects_ids))
print(f"4x4 definitions: {n_map_defs} from the map, +{n_after_triggers - n_map_defs} trigger targets, "
      f"+{n_defs - n_after_triggers} destruction closure = {n_defs} total (cap 255)")
print(f"trigger entries: {len(triggers4)}")
assert n_defs <= 255, "definition cap exceeded"
table_bytes = (n_defs + 1) * 32
print(f"metatiles table: {table_bytes} bytes; scrolltable: {13 + W4*H4} bytes")

# ---------- per-definition LUTs (indexed by packed 4x4 ID) ----------

props = [0] * 256          # low nibble: walkable per quadrant; high nibble: entrance per quadrant
destroy4 = [[0] * 256 for _ in range(4)]
for i, block in enumerate(table):
    if block is None: continue
    p = pack4(i)
    for q in range(4):
        if walk2[block[q]] & 1: props[p] |= 1 << q
        if block[q] == ENTRANCE2: props[p] |= 16 << q
        if block[q] in DESTROY2:
            nb = list(block); nb[q] = DESTROY2[block[q]]
            destroy4[q][p] = pack4(combos[tuple(nb)])

# ---------- emit the binary assets ----------

st4 = bytearray()
for w in (W4*H4, W4, H4, W4*32, H4*32, W4*6):
    st4 += bytes((w & 0xFF, w >> 8))
st4.append(0x02)                                   # OptionByte: size code 4x4
for row in cells:
    st4 += bytes(pack4(i) for i in row)

defs4 = bytearray()
defs4 += bytes((table_bytes & 0xFF, table_bytes >> 8, 0, defs2_raw[3]))   # size, reserved, collision count
defs4 += bytes(32 - 4)
for block in table[1:]:
    for ty in range(4):
        for tx in range(4):
            sub = def2_bytes(block[(ty // 2) * 2 + (tx // 2)])
            o = (ty & 1) * 4 + (tx & 1) * 2
            defs4 += sub[o:o+2]

# ---------- parity check: same tile grid as the original 2x2 data ----------

def render2():
    return [[rd_word(def2_bytes(body2[(y//2)*W2 + (x//2)]), (y & 1)*4 + (x & 1)*2)
             for x in range(W2*2)] for y in range(H2*2)]

def render4():
    body = bytes(st4[13:])
    return [[rd_word(defs4, ((body[(y//4)*W4 + (x//4)] >> 5) | (body[(y//4)*W4 + (x//4)] << 3) & 0xFF) % 256 * 32
                     + (y % 4)*8 + (x % 4)*2)
             for x in range(W4*4)] for y in range(H4*4)]

ref, got = render2(), render4()
assert got == ref, "4x4 map renders a different background!"
print(f"parity check OK: same {len(ref[0])}x{len(ref)} tile background")

with open(os.path.join(HERE, 'assets', 'scrolltable.bin'), 'wb') as f: f.write(st4)
with open(os.path.join(HERE, 'assets', 'metatiles.bin'), 'wb') as f: f.write(defs4)
for name in ('tiles.bin', 'palette.bin', 'sprite_tiles.bin', 'sprite_palette.bin', 'village.psg'):
    shutil.copyfile(os.path.join(SRCDIR, 'assets', name), os.path.join(HERE, 'assets', name))

# ---------- emit resources.c (sprite tables only) and generated_luts.c ----------

cut = res_src.index('const unsigned char metatilesMetaLUT')
with open(os.path.join(HERE, 'resources.c'), 'w', newline='\n') as f:
    f.write("/* sprite animation tables, taken verbatim from the gslib_demo example */\n")
    f.write(res_src[:cut].rstrip() + '\n')

def c_array(name, data, per_line=16):
    lines = [f"const unsigned char {name}[{len(data)}] = {{"]
    for i in range(0, len(data), per_line):
        chunk = ', '.join(f'0x{b:02x}' for b in data[i:i+per_line])
        lines.append(f"  {chunk}{',' if i + per_line < len(data) else ''}")
    return '\n'.join(lines) + '\n};'

out = ["/* generated by derive_demo.py - do not edit */", ""]
out.append(f"/* player and window start, adjusted for the map crop */")
out.append(f"#define PLAYER_START_X {PLAYER_START[0]}")
out.append(f"#define PLAYER_START_Y {PLAYER_START[1]}")
out.append(f"#define WINDOW_START_X {WINDOW_START[0]}")
out.append(f"#define WINDOW_START_Y {WINDOW_START[1]}")
out.append("")
out.append("/* per-quadrant properties, indexed by packed 4x4 metatile ID:")
out.append("   bits 0-3 = quadrant is walkable, bits 4-7 = quadrant is the dungeon entrance")
out.append("   (quadrant index: bit0/4 = top-left, +1 right, +2 bottom) */")
out.append(c_array('metatilesPropsLUT', props))
out.append("")
out.append("/* destruction tables, one per quadrant: the packed 4x4 metatile that")
out.append("   replaces this one when the given quadrant is destroyed (0 = not destructible) */")
flat = "const unsigned char metatilesDestructionLUT[4][256] = {\n"
for q in range(4):
    rows = []
    for i in range(0, 256, 16):
        rows.append('    ' + ', '.join(f'0x{b:02x}' for b in destroy4[q][i:i+16]))
    flat += "  {\n" + ',\n'.join(rows) + "\n  }" + (',' if q < 3 else '') + "\n"
flat += "};"
out.append(flat)
out.append("")
out.append("/* scripted triggers: fired when (metatile, quadrant) is destroyed;")
out.append("   effects are (column, row, new metatile) in 4x4 metatile units */")
out.append("typedef struct\n{\n\tunsigned char tx;\n\tunsigned char ty;\n\tunsigned char metatile;\n} TriggerEffect;")
out.append("")
out.append("typedef struct\n{\n\tunsigned char activator;\n\tunsigned char quadrant;\n\tunsigned char effectsCount;\n\tconst TriggerEffect * effects;\n} Trigger;")
out.append("")
for n, (i, q, effects) in enumerate(triggers4):
    body = ', '.join(f"{{ {cx}, {cy}, 0x{pack4(d):02x} }}" for cx, cy, d in effects)
    out.append(f"const TriggerEffect trigger{n}Effects[{len(effects)}] = {{ {body} }};")
out.append("")
out.append(f"const Trigger triggers[{len(triggers4)}] =\n{{")
for n, (i, q, effects) in enumerate(triggers4):
    out.append(f"\t{{ 0x{pack4(i):02x}, {q}, {len(effects)}, trigger{n}Effects }},")
out.append("};")
out.append("")
out.append(f"#define TRIGGERS_COUNT {len(triggers4)}")
out.append("")

with open(os.path.join(HERE, 'generated_luts.c'), 'w', newline='\n') as f:
    f.write('\n'.join(out))

print("assets/, resources.c and generated_luts.c written")
