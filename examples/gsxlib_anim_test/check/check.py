"""examples/gsxlib_anim_test run headless (ONIKIRI's smsprof) against the
Python model of GSXAnim (model.py), VBlank by VBlank: each table of
tables.py in turn, with its budget, its launches and its budget changes.

After every GSL_animVBlank the whole of VRAM and CRAM must be what the model
has - what they held when the table was set up, and the model's writes since
- and the tiles GSL_animVBlank says still wait, the model's. GSL_animInit's
answer must be the model's, every table GSL_animInit refuses too. It also
times GSL_animVBlank and GSL_animUpdate, and works out from the VBlanks what
a tile, a palette run and a colour cost.

smsprof is ONIKIRI's tools/profile/smsprof.py, a headless Master System
(it needs the z80 package: pip install z80): set SMSPROF to its folder.

    python check.py [rom]
"""
import os
import sys

import model
from tables import TABLES

HERE = os.path.dirname(os.path.abspath(__file__))
ROM = os.path.join(os.path.dirname(HERE), 'gsxlib_anim_test.sms')


def smsprof():
    where = os.environ.get('SMSPROF')
    if not where or not os.path.isfile(os.path.join(where, 'smsprof.py')):
        sys.exit("set SMSPROF to the folder of ONIKIRI's smsprof.py (its tools/profile)")
    sys.path.insert(0, where)
    import smsprof as sp
    return sp


SP = smsprof()


class Stopped(Exception):
    """the ROM stopped: no frame comes"""


class Vdp(SP.Sms):
    """smsprof's Master System with VRAM and CRAM kept, from the port writes"""

    def __init__(self, rom):
        super().__init__(rom)
        self.vram = bytearray(0x4000)
        self.cram = bytearray(32)
        self.addr = 0
        self.code = 0
        self.low = None

    def _input(self, port):
        if (port & 0xC0) == 0x80:
            self.low = None             # a status or data read starts a pair of control writes over
        return super()._input(port)

    def _output(self, port, value):
        if (port & 0xC1) == 0x81:
            if self.low is None:
                self.low = value
            else:
                self.code = value >> 6
                self.addr = ((value & 0x3F) << 8) | self.low
                self.low = None
        elif (port & 0xC1) == 0x80:
            self.low = None
            if self.code == 3:
                self.cram[self.addr & 31] = value
            else:
                self.vram[self.addr & 0x3FFF] = value
            self.addr = (self.addr + 1) & 0x3FFF
        super()._output(port, value)


def main():
    rom = sys.argv[1] if len(sys.argv) > 1 else ROM
    sms = Vdp(rom)
    s = sms.syms
    s['_Input_update'] = s['_frame']        # smsprof counts frames from it
    s['_cameraX'] = 0xC000
    marks = {s[n]: n for n in ('_frame', '_started', '_updated', '_GSL_animVBlank', '_GSL_animUpdate')}
    var = {n: s['_' + n] for n in ('sel', 'poked', 'budget', 'launch', 'answer', 'waiting')}

    failures = []
    costs = []                  # (tiles, runs, colours, cycles) of each GSL_animVBlank that wrote
    updates = []                # cycles of each GSL_animUpdate
    vblank_most = 0             # cycles from the VBlank interrupt to its writes' end, the most
    t = 0                       # the table
    k = None                    # its frame; None till it is set up
    image = cram = None
    m = None
    budget = TABLES[0]['budget']
    sms.mem[var['budget']] = budget
    began = {}
    work = None
    last_int = 0
    expected = None

    def fail(what):
        failures.append('%s, frame %s: %s' % (TABLES[t]['name'], k, what))

    # a ROM that stops is a failure, not a wait: cycles since the last frame, counted even when nothing else comes
    # (interrupts off, or the frame interrupt turned off by a stray VDP write)
    quiet = [None]              # from the first frame on (the boot clears and loads VRAM for ~20 frames)

    def on_step(pc, cycles):
        if quiet[0] is None:
            return
        quiet[0] += cycles
        if quiet[0] > 20 * 59736:
            raise Stopped('no frame for 20 frames of cycles: the ROM stopped at 0x%04X' % pc)

    try:
        for kind, what, now in sms.frames(10 ** 9, lambda f: 0, tuple(marks), step=20000, on_step=on_step):
            if kind == 'int':
                last_int = now
                continue
            if kind == 'bp' and marks[what] == '_frame':
                quiet[0] = 0
            if kind != 'bp':
                continue
            n = marks[what]
            if n in ('_GSL_animVBlank', '_GSL_animUpdate'):
                began[n] = now
            elif n == '_started':
                k = 0
                image = bytearray(sms.vram)
                cram = bytearray(sms.cram)
                spec = TABLES[t]
                try:
                    m = model.Model(model.Table(spec['blob']), spec['first'])
                    expected = model.OK
                except model.Refused as r:
                    m, expected = None, r.code
                answer = sms.peek(var['answer'])
                if answer != expected:
                    fail('GSL_animInit answered %d, the model %d' % (answer, expected))
            elif n == '_frame' and k is not None:
                spent = now - began.pop('_GSL_animVBlank')
                if last_int:
                    vblank_most = max(vblank_most, now - last_int)
                spec = TABLES[t]
                if m is not None:
                    tiles, colours, waiting = m.vblank(budget)
                    for at, p in tiles:
                        image[at:at + 32] = p
                    for e, c in colours:
                        cram[e] = c
                    if tiles or colours:
                        animations, runs, palettes, colour_runs = m.wrote
                        costs.append(((1, len(tiles), animations, runs, 1 if tiles else 0,
                                       palettes, colour_runs, len(colours), 1 if colours else 0), spent))
                else:
                    waiting = 0
                got = sms.peek(var['waiting'])
                if got != waiting:
                    fail('GSL_animVBlank answered %d waiting, the model %d' % (got, waiting))
                if bytes(sms.vram) != bytes(image):
                    at = next(i for i in range(0x4000) if sms.vram[i] != image[i])
                    fail('VRAM differs from 0x%04X (tile %d): %02X, the model %02X'
                         % (at, at // 32, sms.vram[at], image[at]))
                    image = bytearray(sms.vram)     # one report a difference
                if bytes(sms.cram) != bytes(cram):
                    e = next(i for i in range(32) if sms.cram[i] != cram[i])
                    fail('CRAM entry %d is %02X, the model %02X' % (e, sms.cram[e], cram[e]))
                    cram = bytearray(sms.cram)
                # what the game does on this frame, after its VBlank
                if k + 1 >= spec['frames']:
                    print('  %-40s %s' % (spec['name'], 'ok' if not failures else '%d differences so far' % len(failures)),
                          flush=True)
                    t += 1
                    k = None
                    if t == len(TABLES):
                        break
                    sms.mem[var['sel']] = t
                    sms.mem[var['poked']] = 1
                    quiet[0] = None             # the ROM reloads its tiles: not counted
                    budget = TABLES[t]['budget']
                    sms.mem[var['budget']] = budget
                    continue
                if k in spec['launches']:
                    sms.mem[var['launch']] = spec['launches'][k]
                    if m is not None:
                        m.launch(spec['launches'][k])
                if k in spec['budgets']:
                    budget = spec['budgets'][k]
                    sms.mem[var['budget']] = budget
                if m is not None:
                    m.update()
                    w = m.work
                    work = (1, w['events'], w['events'] * len(m.states), w['events'] * w['counting'], w['fires'],
                            w['lists'], w['runs'], w['palettes'])
                else:
                    work = None
                k += 1
            elif n == '_updated':
                spent = now - began.pop('_GSL_animUpdate')
                if work is not None:
                    updates.append((work, spent))

    except Stopped as e:
        fail(str(e))

    print(os.path.basename(rom))
    for f in failures[:30]:
        print('  ' + f)
    if len(failures) > 30:
        print('  ... %d more' % (len(failures) - 30))
    print('%d tables: %s' % (len(TABLES), 'all as modelled' if not failures else '%d differences' % len(failures)))
    report(costs, updates, vblank_most)
    return 1 if failures else 0


def report(costs, updates, vblank_most):
    """the costs, in cycles: least squares of each call over what it did, and how far the fit is off"""
    if costs:
        a, off = fit(costs)
        print('GSL_animVBlank that writes: %d + %d a tile + %d a tile animation + %d a run + %d with tiles '
              '+ %d a palette animation + %d a run of colours + %d a colour + %d with colours '
              '(%d calls, the fit %d off at the most)'
              % tuple([round(v) for v in a] + [len(costs), off]))
        print('  the longest: %d cycles; from the VBlank to the end of its writes, the most: %d'
              % (max(c for _, c in costs), vblank_most))
    if updates:
        a, off = fit(updates)
        print('GSL_animUpdate: %d + %d when a step is due + %d an animation then + %d one counting then + %d a step '
              '+ %d a tile animation listing + %d a run listed + %d a palette animation due (%d calls, the fit %d off at the most)'
              % tuple([round(v) for v in a] + [len(updates), off]))
        print('  %d to %d cycles a frame' % (min(c for _, c in updates), max(c for _, c in updates)))


def fit(rows):
    """least squares of cycles over the features of each row -> (coefficients, the most it is off)"""
    n = len(rows[0][0])
    ata = [[0.0] * n for _ in range(n)]
    atb = [0.0] * n
    for v, c in rows:
        for i in range(n):
            atb[i] += v[i] * c
            for j in range(n):
                ata[i][j] += v[i] * v[j]
    for i in range(n):
        ata[i][i] += 1e-6           # a feature that never varies
    for i in range(n):
        p = max(range(i, n), key=lambda r: abs(ata[r][i]))
        ata[i], ata[p] = ata[p], ata[i]
        atb[i], atb[p] = atb[p], atb[i]
        for r in range(n):
            if r != i:
                f = ata[r][i] / ata[i][i]
                ata[r] = [ata[r][j] - f * ata[i][j] for j in range(n)]
                atb[r] -= f * atb[i]
    a = [atb[i] / ata[i][i] for i in range(n)]
    off = max(abs(c - sum(x * y for x, y in zip(a, v))) for v, c in rows)
    return a, off


if __name__ == '__main__':
    sys.exit(main())
