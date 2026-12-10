"""GSXLib/viewer's templates (data version 4) run headless against the model
(model.py): each patched by patch_rom.py with a map of its tiles and an
animation table of tables.py - and once after a strip table - the camera
scrolling in turbo both ways at once (a column and a row in every VBlank:
the viewer's heaviest), button 2 launching the animations one by one.

After each GSL_animVBlank the tiles in VRAM and the CRAM must be what the
model has - what was loaded, and the model's writes since - and the tiles
it says still wait, the model's; the first frames all written with the
display off; each VBlank the colours (a budget of 0), then the tiles with
the budget the V counter gives; the launches in turn, 0, 1, 2...; and every
VBlank's writes over before the display starts again. Then the screen a table GSL_animInit
refuses stops at (past patch_rom.py), and the tables patch_rom.py refuses.

    python viewer.py [--only mt2|mt4|mt8|raw] [--frames N] [--viewer DIR]

Build the templates first (make in GSXLib/viewer): it reads their .noi.
smsprof is ONIKIRI's tools/profile/smsprof.py: set SMSPROF to its folder."""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile

import model
from check import SP, Vdp, Stopped
from tables import TABLES, pattern

HERE = os.path.dirname(os.path.abspath(__file__))
FORK = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
PATCH = os.path.join(FORK, 'GSXLib', 'viewer', 'patch_rom.py')

ap = argparse.ArgumentParser()
ap.add_argument('--viewer', default=os.path.join(FORK, 'GSXLib', 'viewer'))
ap.add_argument('--only', help="one template: mt2, mt4, mt8 or raw")
ap.add_argument('--frames', type=int, default=200)
ARGS = ap.parse_args()

FLUSH = 255                         # its budget with the display off, at the start
TILE_AREA = 0x3800                  # the tiles' VRAM, below the name table
MAP_W, MAP_H = 640, 320             # px: room to scroll 128 px down, and back
PALETTE = bytes(range(0, 64, 4))
TEMPLATES = [('mt2', '2'), ('mt4', '4'), ('mt8', '8'), ('raw', 'raw')]

# the test ROM's tables the viewer plays: all it takes, tiles loaded at 0
PLAYED = [t for t in TABLES if t['name'] not in ('first tile 256',)]
V2, GRADIENT, WAVE, TAPER = 0xF2, 0x04, 0x08, 0x20
LAKE = bytes([V2, 2, 0, 0, 0x00, 0x01,
              168, GRADIENT | WAVE | TAPER, 0x00, 0x01, 0x80, 0x01, 0, 12, 0x40, 0x00, 4])


def W(v):
    return [v & 0xFF, (v >> 8) & 0xFF]


def refused(spec):
    try:
        model.Table(spec['blob'])
        return False
    except model.Refused:
        return True


def tiles_for(blob):
    """the tileset: every tile the table drives, and a few"""
    t = model.Table(blob)
    most = max([p // 32 for a in t.animations if a.tile for p in a.places] + [3])
    return b''.join(pattern(70000 + k) for k in range(most + 1))


def metatile_data(n, count):
    """scrolltable and definitions of a MAP_W x MAP_H px map of n x n tile
    metatiles that show the count tiles in turn"""
    b, r, px = 2 * n * n, {2: 3, 4: 5, 8: 7}[n], 8 * n
    w, h = MAP_W // px, MAP_H // px
    d = -(-count // (n * n))
    defs = bytearray(b * (d + 1))
    defs[0:2] = W(len(defs))
    for i in range(d):
        for k in range(n * n):
            defs[b * (i + 1) + 2 * k:b * (i + 1) + 2 * k + 2] = W((i * n * n + k) % count)

    def packed(i):
        return ((i << r) | (i >> (8 - r))) & 0xFF

    body = bytes(packed(1 + (x + 3 * y) % d) for y in range(h) for x in range(w))
    st = bytes(W(w * h) + W(w) + W(h) + W(w * px) + W(h * px) + W(w * (216 // px)) + [{2: 1, 4: 2, 8: 3}[n]]) + body
    return st, bytes(defs)


def raw_map(count):
    w, h = MAP_W // 8, MAP_H // 8
    return bytes(W(w) + W(h) + sum((W((x + 3 * y) % count) for y in range(h) for x in range(w)), []))


def patch(tmp, template, name, mt, anims, strips=None):
    """the template patched: the ROM's path, or patch_rom.py's complaint"""
    tiles = tiles_for(anims) if not refused({'blob': anims}) else pattern(1) * 4
    files = {'tiles': tiles, 'palette': PALETTE, 'anims': anims}
    count = len(tiles) // 32
    if mt == 'raw':
        files['tilemap'] = raw_map(count)
    else:
        files['scrolltable'], files['metatiles'] = metatile_data(int(mt), count)
    if strips is not None:
        files['strips'] = strips
    args = [sys.executable, PATCH, os.path.join(ARGS.viewer, template), os.path.join(tmp, name + '.sms'), '--mt', mt]
    for k, v in files.items():
        p = os.path.join(tmp, name + '.' + k + '.bin')
        open(p, 'wb').write(v)
        args += ['--' + k, p]
    r = subprocess.run(args, capture_output=True, text=True)
    if r.returncode:
        return None, (r.stdout + r.stderr).strip()
    shutil.copy(os.path.join(ARGS.viewer, template[:-4] + '.noi'), os.path.join(tmp, name + '.noi'))
    return os.path.join(tmp, name + '.sms'), None


def pad(f):
    """still for 10 frames, then in turbo right and down 16 frames, left and
    up 16, over and over (128 px each way: a column and a row each VBlank);
    button 2 down a frame in every 7"""
    keys = 0
    if f >= 10:
        keys = SP.B1 | ((SP.RIGHT | SP.DOWN) if (f - 10) % 32 < 16 else (SP.LEFT | SP.UP))
    if f >= 12 and (f - 12) % 7 == 0:
        keys |= SP.B2
    return keys


class Run:
    """a patched ROM played against the model"""

    def __init__(self, rom, blob):
        self.sms = Vdp(rom)
        s = self.sms.syms
        s['_Input_update'] = s['_GSL_stripsUpdate']     # the main loop's: smsprof counts frames from it
        s['_cameraX'] = 0xC000
        self.marks = {s['_GSL_animVBlank']: 'vblank', s['_GSL_animUpdate']: 'update',
                      s['_GSL_animLaunch']: 'launch', s['_fatal']: 'fatal'}
        self.m = model.Model(model.Table(blob), 0)
        self.count = blob[1] + blob[2]
        self.image = self.cram = None
        self.pending = None         # the budget of the GSL_animVBlank call not checked yet
        self.flushes = 0            # its calls with the display off
        self.launches = 0
        self.vblanks = 0            # the main loop's VBlanks
        self.calls = 0              # GSL_animVBlank's calls in this one
        self.budgets = []           # the tiles' budget of each
        self.wrote = 0              # the calls that wrote
        self.began = 0              # into its frame each VBlank's first call began, the latest (cycles)
        self.ended = 0              # ...and its writes ended
        self.heaviest = (0, 0)      # (tiles, cycles) of the longest call that wrote
        self.failures = []

    def fail(self, what):
        self.failures.append(what)

    def settle(self, now):
        """the last GSL_animVBlank call's writes, against the model's: the
        tiles it says still wait"""
        tiles, colours, waiting = self.m.vblank(self.pending)
        for at, p in tiles:
            self.image[at:at + 32] = p
        for e, c in colours:
            self.cram[e] = c
        vram = self.sms.vram
        if vram[:TILE_AREA] != self.image[:TILE_AREA]:
            at = next(i for i in range(TILE_AREA) if vram[i] != self.image[i])
            self.fail('VRAM differs from 0x%04X (tile %d): %02X, the model %02X' % (at, at // 32, vram[at], self.image[at]))
            self.image[:TILE_AREA] = vram[:TILE_AREA]
        if self.sms.cram != self.cram:
            e = next(i for i in range(32) if self.sms.cram[i] != self.cram[i])
            self.fail('CRAM entry %d is %02X, the model %02X' % (e, self.sms.cram[e], self.cram[e]))
            self.cram = bytearray(self.sms.cram)
        if self.pending != FLUSH and (tiles or colours):
            self.wrote += 1
            if now - self.start > self.heaviest[1]:
                self.heaviest = (len(tiles), now - self.start)
        self.pending = None
        return waiting

    def play(self, frames):
        quiet = [None]

        def on_step(pc, cycles):
            if quiet[0] is not None:
                quiet[0] += cycles
                if quiet[0] > 20 * SP.FRAME:
                    raise Stopped('no VBlank for 20 frames: stopped at 0x%04X' % pc)

        sms = self.sms
        try:
            for kind, what, now in sms.frames(frames, pad, tuple(self.marks), step=20000, on_step=on_step):
                if kind == 'int':
                    quiet[0] = 0
                    continue
                if kind != 'bp':
                    continue
                mark = self.marks[what]
                if mark == 'fatal':
                    self.fail('stopped at fatal: GSL_animInit %d' % sms.peek(sms.syms['_anim_answer']))
                    return
                if mark == 'vblank':
                    budget = sms.m.a
                    if self.image is None:      # loaded, nothing animated yet
                        self.image, self.cram = bytearray(sms.vram), bytearray(sms.cram)
                    elif self.pending is not None:
                        before = self.pending
                        waiting = self.settle(now)
                        # with the display off: called again, it returned more than 0
                        if before == FLUSH and (budget == FLUSH) != (waiting > 0):
                            self.fail('with the display off, %d waiting and called %s' % (
                                waiting, 'again' if budget == FLUSH else 'no more'))
                    if budget == FLUSH:
                        self.flushes += 1
                    else:
                        # each VBlank of the main loop: the colours (0), then the tiles, a budget from the V counter
                        self.calls += 1
                        if self.calls == 1:
                            if budget:
                                self.fail('the colours with a budget of %d' % budget)
                            self.began = max(self.began, now % SP.FRAME)
                        elif self.calls == 2:
                            self.budgets.append(budget)
                        else:
                            self.fail('GSL_animVBlank called %d times in a VBlank' % self.calls)
                    self.pending = budget
                    self.start = now
                elif mark == 'update':
                    if self.calls != 2:
                        self.fail('GSL_animUpdate after %d GSL_animVBlank calls' % self.calls)
                    self.calls = 0
                    returned = sms.m.a
                    waiting = self.settle(now)
                    if returned != waiting:
                        self.fail('GSL_animVBlank answered %d waiting, the model %d' % (returned, waiting))
                    self.vblanks += 1
                    into = now % SP.FRAME
                    self.ended = max(self.ended, into)
                    if into > SP.VBLANK:
                        self.fail('the VBlank writes ended %d cycles into the frame, past the VBlank (%d)'
                                  % (into, SP.VBLANK))
                    self.m.update()
                elif mark == 'launch':
                    if self.pending is not None:    # the last call with the display off: it returned 0
                        waiting = self.settle(now)
                        if waiting:
                            self.fail('the display turned on with %d tiles waiting' % waiting)
                    number = sms.m.a
                    if number != self.launches % self.count:
                        self.fail('launched %d, not %d' % (number, self.launches % self.count))
                    self.launches += 1
                    self.m.launch(number)
        except Stopped as e:
            self.fail(str(e))
        if not self.flushes and self.count:
            self.fail('nothing written with the display off')


def stops(rom, frames=30):
    """where the viewer stops: at fatal (GSL_animInit's answer), or None if it runs on"""
    sms = SP.Sms(rom)
    sms.syms['_Input_update'] = sms.syms['_GSL_stripsUpdate']
    sms.syms['_cameraX'] = 0xC000
    fatal = sms.syms['_fatal']
    for kind, what, now in sms.frames(frames, lambda f: 0, (fatal,)):
        if kind == 'bp' and what == fatal:
            return sms.peek(sms.syms['_anim_answer'])
    return None


def main():
    templates = [t for t in TEMPLATES if not ARGS.only or t[0] == ARGS.only]
    bad = 0
    tmp = tempfile.mkdtemp(prefix='gsxanim_viewer_')
    try:
        for short, mt in templates:
            template = 'gsxlib_viewer_%s.sms' % short
            print(template, flush=True)
            began = ended = 0
            runs = [(spec['name'], spec['blob'], None) for spec in PLAYED if not refused(spec)]
            runs.append(('loop, after a strip table', PLAYED[0]['blob'], LAKE))
            for k, (name, blob, strips) in enumerate(runs):
                rom, err = patch(tmp, template, '%s_%d' % (short, k), mt, blob, strips)
                if err:
                    print('  %-38s patch_rom.py refused it: %s' % (name, err))
                    bad += 1
                    continue
                r = Run(rom, blob)
                r.play(ARGS.frames)
                began, ended = max(began, r.began), max(ended, r.ended)
                what = '%3d VBlanks, %3d calls wrote, budgets %5s, the heaviest %2d tiles in %5d cycles' % (
                    r.vblanks, r.wrote, '%d-%d' % (min(r.budgets), max(r.budgets)) if r.budgets else '-',
                    r.heaviest[0], r.heaviest[1])
                print('  %-38s %s: %s' % (name, what, 'as modelled' if not r.failures else 'OFF'), flush=True)
                if r.failures:
                    bad += 1
                    for f in r.failures[:5]:
                        print('       ' + f)
            print('  the VBlank: the animations began %d cycles in at the latest, their writes over %d in '
                  '(the display starts at %d)' % (began, ended, SP.VBLANK))
            # a table GSL_animInit refuses, past patch_rom.py: the version byte changed
            rom, err = patch(tmp, template, '%s_refused' % short, mt, PLAYED[0]['blob'])
            image = bytearray(open(rom, 'rb').read())
            at = image.find(PLAYED[0]['blob'], 0xC000)
            image[at] = 0xA2
            open(rom, 'wb').write(image)
            answer = stops(rom)
            print('  %-38s %s' % ('a refused table (version 0xA2)', 'stops at fatal, GSL_animInit %s' % answer
                                  if answer == model.BAD_VERSION else 'WRONG: %s' % answer))
            bad += answer != model.BAD_VERSION
        print('patch_rom.py')
        for spec in [s for s in TABLES if refused(s)]:
            rom, err = patch(tmp, 'gsxlib_viewer_mt4.sms', 'refused', '4', spec['blob'])
            print('  %-38s %s' % (spec['name'], ('refused: ' + err.replace('error: ', '')) if err else 'TAKEN'))
            bad += err is None
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print('all as modelled' if not bad else '%d off' % bad)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
