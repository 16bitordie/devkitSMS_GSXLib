"""GSXLib/viewer's templates run headless against the model (lockstep.py):
each patched by its patch_rom.py with a plain map of bars and a strip table
of either version, the camera driven on the pad - steps of 1 and 8 px both
ways, stops, and against the map's edges - frame by frame; then the screens
the viewer must show when it can't run: unpatched, a table GSL_stripsInit
refuses; and the tables patch_rom.py must refuse.

    python viewer.py [frames] [--viewer DIR]

Build the templates first (make in GSXLib/viewer): it reads their .noi.
--viewer checks the templates in another folder (built some other way)."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

import common
import lockstep

ap = argparse.ArgumentParser()
ap.add_argument('frames', nargs='?', type=int, default=600)
ap.add_argument('--viewer', default=os.path.join(common.FORK, 'GSXLib', 'viewer'))
ap.add_argument('--only', help="one template, mt2, mt4, mt8 or raw")
ARGS = ap.parse_args()
VIEWER = ARGS.viewer
PATCH = os.path.join(common.FORK, 'GSXLib', 'viewer', 'patch_rom.py')
FRAMES = ARGS.frames
RAN_MOST = 10       # frames a run may leave unchecked: the boot's, init's


def W(v):
    return [v & 0xFF, (v >> 8) & 0xFF]


V2, GRADIENT, WAVE, HALF, TAPER, COLORS, TWO = 0xF2, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80
TOP = [0, COLORS, *W(0x100), 1, 1, 0x3F, 0x20, 0x00]       # a top strip with colours
TABLES = [
    ('v1: three bands of sky', [4, 0, 0, *W(0x0033), 2, 0, *W(0x0066), 4, 0, *W(0x009A), 6, 0, *W(0x0100)]),
    ('v1, modes 1 and 2', [4, 0, 1, *W(0x0080), 3, 2, *W(-0x0040), 5, 1, *W(-0x0120), 9, 0, *W(0x0100)]),
    ('v2: all at once', [V2, 7,
                         0, GRADIENT | 0, *W(0x0008), *W(0x0040),
                         24, WAVE | HALF | 1, *W(0x0040), 2, 16, *W(0x0020),
                         40, 2, *W(0x0050),
                         41, GRADIENT | 0, *W(0x0060), *W(0x0100),
                         90, 0, *W(0x0100),
                         150, GRADIENT | WAVE | 0, *W(0x0100), *W(0x0180), 5, 40, *W(0x0080),
                         190, 1, *W(0x0300)]),
    ('v2: one strip, a gradient', [V2, 1, 0, GRADIENT | HALF | 0, *W(0x0020), *W(0x0100)]),
    ('v2: a lake', [V2, 2, 0, 0, *W(0x0100),
                    168, GRADIENT | WAVE | TAPER | 0, *W(0x0100), *W(0x0180), 0, 12, *W(0x0040), 4]),
    ('v2: tapered, and a wave', [V2, 4, 0, WAVE | TAPER | HALF | 0, *W(0x0020), 3, 30, *W(-0x0030), 0,
                                 60, 0, *W(0x0080),
                                 70, WAVE | 0, *W(0x0100), 2, 20, *W(0x0020),
                                 100, 1, *W(0x0200)]),
    ('v2: colours, a flooded floor', [V2, 7,
                                     0, COLORS, *W(0x0020), 2, 1, 0x3F, 0x20, 0x00, 4, 0x03, 0x02, 0x01,
                                     16, 0, *W(0x0040), 32, 0, *W(0x0060), 48, 0, *W(0x0080), 64, 0, *W(0x0100),
                                     150, COLORS, *W(0x0100), 1, 1, 0x3F, 0x3F, 0x3F,
                                     152, COLORS | WAVE, *W(0x0100), 2, 24, *W(0x0040),
                                     2, 1, 0x3C, 0x30, 0x10, 4, 0x33, 0x22, 0x11]),
    ('v2: colours, two by two', [V2, 4, *TOP, 40, COLORS, *W(0x0080), 1, TWO | 1, 0x0F, 0x01, 0x00,
                                 90, COLORS | WAVE | HALF, *W(0x0100), 3, 16, *W(0x0040), 1, TWO | 1, 0x3C, 0x10, 0x00,
                                 140, COLORS, *W(0x0100), 1, TWO | 1, 0x3F, 0x20, 0x00]),
    ('v1: the playfield alone', [1, 0, 0, *W(0x0100)]),
]
COLORED = next(k for k, t in enumerate(TABLES) if 'colours' in t[0])
REFUSED = [         # patch_rom.py must refuse them
    ('three waves', [V2, 4, 0, 0, *W(0x100), 50, WAVE, *W(0x100), 4, 16, *W(0x10),
                     60, WAVE, *W(0x100), 4, 16, *W(0x10), 70, WAVE, *W(0x100), 4, 16, *W(0x10)]),
    ('140 lines a value each', [V2, 2, 0, GRADIENT, *W(0x40), *W(0x100), 140, 0, *W(0x100)]),
    ('nine gradients', [V2, 11, 0, 0, *W(0x100)]
     + sum([[10 + 2 * k, GRADIENT, *W(0x100), *W(0x200)] for k in range(9)], []) + [28, 0, *W(0x100)]),
    ('mode 3', [V2, 2, 0, 0, *W(0x100), 50, 3, *W(0x100)]),
    ('a v2 flag in v1', [1, 0, GRADIENT, *W(0x100)]),
    ('lines not ascending', [V2, 3, 0, 0, *W(0x100), 20, 0, *W(0x100), 20, 0, *W(0x80)]),
    ('a wave of 32 px', [V2, 2, 0, 0, *W(0x100), 50, WAVE, *W(0x100), 32, 16, *W(0x10)]),
    ('tapered, and no wave', [V2, 2, 0, 0, *W(0x100), 50, TAPER, *W(0x100), 0]),
    ('tapered, and no amplitude', [V2, 2, 0, 0, *W(0x100), 150, WAVE | TAPER, *W(0x100), 0, 16, *W(0x10), 0]),
    ('tapered, to 32 px', [V2, 2, 0, 0, *W(0x100), 180, WAVE | TAPER, *W(0x100), 0, 16, *W(0x10), 32]),
    ('tapered, over 128 values', [V2, 2, 0, 0, *W(0x100), 64, WAVE | TAPER, *W(0x100), 0, 16, *W(0x10), 1]),
    ('tapered, past the room', [V2, 2, 0, 0, *W(0x100), 118, WAVE | TAPER, *W(0x100), 0, 16, *W(0x10), 5]),
    ('tapered, its byte missing', [V2, 2, 0, 0, *W(0x100), 180, WAVE | TAPER, *W(0x100), 2, 16, *W(0x10)]),
    ('a byte too many', [4, 0, 0, *W(0x0033), 2, 0, *W(0x0066), 4, 0, *W(0x009A), 6, 0, *W(0x0100), 0]),
    ('colours, none on top', [V2, 2, 0, 0, *W(0x100), 50, COLORS, *W(0x100), 1, 1, 1, 2, 3]),
    ('colours on line 3', [V2, 2, *TOP, 3, COLORS, *W(0x100), 1, 1, 1, 2, 3]),
    ('colours, 12 lines', [V2, 2, *TOP, 50, COLORS, *W(0x100), 12] + 12 * [1, 1, 2, 3]),
    ('colours, entry 30', [V2, 2, *TOP, 50, COLORS, *W(0x100), 1, 30, 1, 2, 3]),
    ('colours, two on 2 lines', [V2, 2, *TOP, 50, COLORS, *W(0x100), 2, TWO | 1, 1, 2, 3, 1, 1, 2, 3]),
    ('colours, over the next', [V2, 3, *TOP, 50, COLORS, *W(0x100), 3] + 3 * [1, 1, 2, 3]
     + [52, COLORS, *W(0x100), 1, 1, 1, 2, 3]),
    ('colours, past the room', [V2, 6, *TOP]
     + sum([[20 * k, COLORS, *W(0x100), 10] + 10 * [1, 1, 2, 3] for k in range(1, 6)], [])),
    ('colours, a byte missing', [V2, 2, *TOP, 50, COLORS, *W(0x100), 1, 1, 1, 2]),
]

# the map: bars, 4 px light and 4 dark, a red mark every metatile (raw: every 4 tiles)
TILES = bytes([0xF0, 0x0F, 0, 0] * 8 + [0x00, 0x0F, 0xF0, 0] * 8)
PALETTE = bytes([0x00, 0x3F, 0x20, 0x00, 0x03])
MAP_PX = 1024


def metatile_data(n):
    """scrolltable and definitions of a 1024 px wide map, the least tall, of
    metatiles n x n tiles"""
    b, r = 2 * n * n, {2: 3, 4: 5, 8: 7}[n]
    px = 8 * n
    w, h = MAP_PX // px, {2: 14, 4: 7, 8: 4}[n]
    defs = bytearray(2 * b)
    defs[0:2] = W(2 * b)
    for k in range(n * n):
        defs[b + 2 * k] = 1 if k % n == 0 else 0     # the mark down its left side
    packed = ((1 << r) | (1 >> (8 - r))) & 0xFF
    st = bytes(W(w * h) + W(w) + W(h) + W(w * px) + W(h * px) + W(w * (216 // px))
               + [{2: 1, 4: 2, 8: 3}[n]]) + bytes([packed] * (w * h))
    return st, bytes(defs)


def raw_map():
    w, h = MAP_PX // 8, 24
    body = []
    for y in range(h):
        for x in range(w):
            body += W(0 if x & 3 else 1)
    return bytes(W(w) + W(h) + body)


def pad(f, sp):
    """the camera on the pad: 1 px a frame right, 8, a stop, 8 left into the
    map's left edge, 1 left there, a stop, 8 right into its right edge"""
    if f < 30:
        return 0
    if f < 150:
        return sp.RIGHT
    if f < 210:
        return sp.RIGHT | sp.B1
    if f < 240:
        return 0
    if f < 330:
        return sp.LEFT | sp.B1
    if f < 380:
        return sp.LEFT
    if f < 410:
        return 0
    return sp.RIGHT | sp.B1


def patch(tmp, template, name, mt, strips=None):
    """template patched: the ROM's path, or patch_rom.py's complaint"""
    files = {'tiles': TILES, 'palette': PALETTE}
    if mt == 'raw':
        files['tilemap'] = raw_map()
    else:
        files['scrolltable'], files['metatiles'] = metatile_data(int(mt))
    if strips is not None:
        files['strips'] = bytes(strips)
    args = [sys.executable, PATCH, os.path.join(VIEWER, template), os.path.join(tmp, name + '.sms'), '--mt', mt]
    for k, v in files.items():
        p = os.path.join(tmp, name + '.' + k + '.bin')
        open(p, 'wb').write(v)
        args += ['--' + k, p]
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode:
        return None, (r.stdout + r.stderr).strip()
    shutil.copy(os.path.join(VIEWER, template[:-4] + '.noi'), os.path.join(tmp, name + '.noi'))
    return os.path.join(tmp, name + '.sms'), None


def run(rom):
    """the viewer against the model, FRAMES frames on the pad"""
    sp, sms = common.load(rom)
    ck = lockstep.Checker(sp, sms, common.code_spans(sms), x_of=lambda: sms.m.hl)
    fatal = sms.syms['_fatal']
    for kind, what, now in sms.frames(FRAMES, lambda f: pad(f, sp), tuple(ck.bps) + (fatal,)):
        if kind == 'bp':
            if what == fatal:
                return ck, "stopped: fatal, GSL_stripsInit %d" % sms.peek(sms.syms['_strips_answer'])
            ck.bp(what)
    return ck, None


def stops(rom, frames=60):
    """where the viewer stops: at fatal (GSL_stripsInit's answer), or None
    if it runs on"""
    sp, sms = common.load(rom)
    fatal = sms.syms['_fatal']
    for kind, what, now in sms.frames(frames, lambda f: 0, (fatal,)):
        if kind == 'bp' and what == fatal:
            return sms.peek(sms.syms['_strips_answer'])
    return None


def main():
    templates = [('gsxlib_viewer_mt2.sms', '2'), ('gsxlib_viewer_mt4.sms', '4'),
                 ('gsxlib_viewer_mt8.sms', '8'), ('gsxlib_viewer_raw.sms', 'raw')]
    if ARGS.only:
        templates = [t for t in templates if t[0] == 'gsxlib_viewer_%s.sms' % ARGS.only]
    bad = 0
    tmp = tempfile.mkdtemp(prefix='gsxstrips_viewer_')
    try:
        for template, mt in templates:
            print(template)
            for k, (name, table) in enumerate(TABLES):
                rom, err = patch(tmp, template, 'mt%s_%d' % (mt, k), mt, table)
                if err:
                    print("  %-28s patch_rom.py refused it: %s" % (name, err))
                    bad += 1
                    continue
                ck, stopped = run(rom)
                r = ck.report.get(0, {})
                if stopped:
                    print("  %-28s %s" % (name, stopped))
                    bad += 1
                    continue
                problems = ck.bad + (1 if ck.ideal_bad else 0) + (1 if ck.hazards else 0)
                ran = r.get('frames', 0) + r.get('quiet', 0)
                if r.get('frames'):
                    what = "%3d frames checked, %3d irqs, written %d-%d cycles in" % (
                        r['frames'], r['irqs'], r['phase'][0], r['phase'][1])
                else:
                    what = "%3d frames with nothing to run" % r.get('quiet', 0)
                if ran < FRAMES - RAN_MOST:
                    problems += 1
                    r['first'] = r.get('first') or "it stopped after %d frames of %d: no VBlank since" % (ran, FRAMES)
                print("  %-28s %s: %s" % (name, what, "as modelled" if not problems else "OFF"))
                if problems:
                    bad += 1
                    print("       " + (r.get('first') or str(ck.ideal_bad[:1] or ck.hazards[:3])))
            # unpatched: NO DATA
            answer = stops(os.path.join(VIEWER, template))
            print("  %-28s %s" % ("unpatched", "stops at fatal" if answer is not None else "RUNS ON"))
            bad += answer is None
            # tables GSL_stripsInit refuses, past patch_rom.py: a byte changed in good ones, the
            # mode of the second strip of the first and the entry of the top one's first colours
            for name, k, byte, value, wanted in (('a refused table (mode 3)', 0, 6, 3, 3),
                                                 ('a refused table (entry 30)', COLORED, 7, 30, 7)):
                rom, err = patch(tmp, template, 'mt%s_refused' % mt, mt, TABLES[k][1])
                image = bytearray(open(rom, 'rb').read())
                at = image.find(bytes(TABLES[k][1]), 0xC000)
                image[at + byte] = value
                open(rom, 'wb').write(image)
                answer = stops(rom)
                print("  %-28s %s" % (name, "stops at fatal, GSL_stripsInit %s" % answer if answer == wanted
                                      else "WRONG: %s" % answer))
                bad += answer != wanted
        print("patch_rom.py")
        for name, table in REFUSED:
            rom, err = patch(tmp, 'gsxlib_viewer_mt4.sms', 'refused', '4', table)
            print("  %-28s %s" % (name, ("refused: " + err.replace('error: ', '')) if err else "TAKEN"))
            bad += err is None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("all as modelled" if not bad else "%d off" % bad)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
