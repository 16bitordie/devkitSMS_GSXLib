"""examples/gsxlib_line_colors run headless (ONIKIRI's smsprof): every write a
run makes - colours, the display off and on - at the cycle the ROM says, the
colours whole below the cut, and put back in the VBlank.

    python check.py

smsprof is ONIKIRI's tools/profile/smsprof.py, a headless Master System (it
needs the z80 package: pip install z80): set SMSPROF to its folder. What it
can't tell is what a write looks like: that is what the ROM is for."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROM = os.path.join(HERE, '..', 'gsxlib_line_colors.sms')


def smsprof():
    where = os.environ.get('SMSPROF')
    if not where or not os.path.isfile(os.path.join(where, 'smsprof.py')):
        sys.exit("set SMSPROF to the folder of ONIKIRI's smsprof.py (its tools/profile)")
    sys.path.insert(0, where)
    import smsprof as sp
    return sp


SP = smsprof()
METHODS = ['RULER COLOUR', 'RULER DISPLAY', 'OUTI', 'LINES', 'BLANK', 'APART', 'BLANK APART', 'MAP COLOURS', 'MAP DISPLAY']
MAP_LINE, MAP_ROWS, MAP_PITCH, MAP_OFF = 63, 32, 4, 196
RULER_LINE, RULER_LINES, RULER_STEP, RULER_BAR, LINE = 96, 80, 2, 84, 228
FIELDS = {'method': (0, 1), 'colors': (1, 1), 'perLine': (2, 1), 'phase': (3, 2), 'sync': (5, 1), 'sprites': (6, 1), 'move': (7, 1)}


class Vdp(SP.Sms):
    """smsprof's Master System with the CRAM and every write to it, or to
    register 1, kept with its time and the line interrupt taken before it"""

    def __init__(self, rom):
        super().__init__(rom)
        self.cram = bytearray(32)
        self.addr = self.code = 0
        self.low = None
        self.log = []                   # (cycles since the last interrupt was taken, its line, what, value)
        self.edges = []                 # (cycles since the V counter's edge into line 0, what, value)
        self.raster = []
        s = self.syms
        s['_Input_update'] = s['_lc_frameStart']
        s['_cameraX'] = s['_lc_c3']
        self.seen = 0
        self.line = None                # the line of the last line interrupt raised
        self.taken = None               # (when it was taken, its line)

    def _follow(self):
        for e in self.raster[self.seen:]:
            if e[0] == 'line':
                self.line = e[2]
            elif e[0] == 'accept':
                self.taken = (e[1], self.line)
        self.seen = len(self.raster)

    def _input(self, port):
        if (port & 0xC0) == 0x80:
            self.low = None
        return super()._input(port)

    def _note(self, what, value):
        self._follow()
        self.edges.append(((self._now() + SP.OUT_TAIL) % SP.FRAME - 70 * LINE, what, value))
        if self.taken:
            at, line = self.taken
            self.log.append((self._now() - at + SP.ACCEPT_CYCLES + SP.OUT_TAIL, line, what, value))

    def _output(self, port, value):
        if (port & 0xC1) == 0x81:
            if self.low is None:
                self.low = value
            else:
                self.code = value >> 6
                self.addr = ((value & 0x3F) << 8) | self.low
                if value == 0x81:
                    self._note('reg1', self.low)
                self.low = None
        elif (port & 0xC1) == 0x80:
            self.low = None
            if self.code == 3:
                self.cram[self.addr & 31] = value
                self._note(self.addr & 31, value)
            self.addr = (self.addr + 1) & 0x3FFF
        super()._output(port, value)


class Bench:
    def __init__(self, rom=ROM):
        self.sms = Vdp(rom)
        self.run = self.sms.frames(10 ** 9, lambda f: 0)
        self.frames(20)

    def frames(self, n):
        for kind, _, _ in self.run:
            if kind == 'int':
                n -= 1
                if n == 0:
                    return

    def set(self, **fields):
        at = self.sms.syms['_now']
        for k, v in fields.items():
            o, size = FIELDS[k]
            for i in range(size):
                self.sms.mem[at + o + i] = (v >> (8 * i)) & 0xFF
        self.sms.mem[self.sms.syms['_poked']] = 1
        self.frames(14)

    def peek(self, name, kind='b'):
        return self.sms.peek(self.sms.syms[name], kind)

    def frame(self):
        """one frame's writes from the line interrupts on, and the CRAM as they leave it"""
        self.sms.log.clear()
        self.frames(1)
        writes = [w for w in self.sms.log if w[1] is not None and w[1] > 7]
        return writes


def expected(m, n, k, phase, sync, spr):
    """the writes a run should make: (phase, what) from the interrupt on the line before the cut"""
    e = 18 if spr else 2
    if m == 0:
        return [(phase + i * (LINE + RULER_STEP) + d, 2) for i in range(RULER_LINES) for d in (0, RULER_BAR)]
    if m == 1:
        return [(phase + i * (LINE + RULER_STEP) + d, 'reg1') for i in range(RULER_LINES) for d in (0, RULER_BAR)]
    if m == 2:
        return [(phase + 16 * i, e + i) for i in range(n)]
    if m == 3:
        return [(phase + LINE * (i // k) + 16 * (i % k), e + i) for i in range(n)]
    if m == 5:
        return [(phase + LINE * (i // 2) + 39 * (i % 2), e + 2 * i) for i in range(n)]
    if m == 6:
        return [(phase, 'reg1')] + [(phase + 48 * (i + 1), e + 2 * i) for i in range(n)] + [(phase + (2 if n > 4 else 1) * LINE + 4, 'reg1')]
    lines = 2 if n > 9 else 1
    return [(phase, 'reg1')] + [(phase + 36 + 4 + 16 * (i + 1), e + i) for i in range(n)] + [(phase + lines * LINE, 'reg1')]


def check_maps(b):
    """the maps' writes, which go by the V counter: each row's a cycle later than the one above's, every frame"""
    colours = [0x0F, 0x3F, 0x03, 0x0C, 0x3C, 0x33]
    bad = n = 0
    for m, colors, spacing, phase in ((7, 3, 16, 172), (7, 3, 16, 204), (7, 3, 20, 172), (7, 3, 20, 204), (7, 6, 16, 173), (7, 1, 16, 190),
                                      (7, 6, 24, 180), (8, 1, 3, 172), (8, 1, 3, 204), (8, 1, 3, 235)):
        b.set(method=m, colors=colors, perLine=spacing, phase=phase, sync=1, sprites=0, move=0)
        b.frames(30)
        want = []
        for r in range(MAP_ROWS):
            t = (MAP_LINE + r * MAP_PITCH) * LINE + r
            if m == 7:
                want += [(t + phase + i * spacing, 2 + i, colours[i]) for i in range(colors)]
                want += [(t + 3 * LINE + 54 + 39 * i, 2 + i, 0x20) for i in range(colors)]
            else:
                want += [(t + MAP_OFF, 'reg1', 0x22), (t + LINE + phase, 'reg1', 0x62)]
        off = b.peek('_tooEarly')
        for _ in range(8):
            b.sms.edges.clear()
            b.frames(1)
            got = [w for w in b.sms.edges if MAP_LINE * LINE <= w[0] < 192 * LINE + 60]
            off = off or got[:len(want)] != want
        n += 1
        if off:
            bad += 1
            print('  %-13s N %d phase %3d spacing %d  OFF' % (METHODS[m], colors, phase, spacing))
    print('  %d maps, %s' % (n, 'every row at its cycle' if not bad else '%d off' % bad))
    return bad


def main():
    b, bad, cases = Bench(), 0, []
    for m in (0, 1):
        cases += [dict(method=m, colors=1, perLine=1, phase=p, sync=1, sprites=0, move=0) for p in (94, 121, 186)]
    for m, ns in ((2, (1, 4, 14)), (3, (5, 12, 14)), (4, (1, 9, 10, 14)), (5, (1, 6, 7)), (6, (1, 4, 5, 7))):
        for n in ns:
            for sync in (1, 0):
                for spr in (0, 1):
                    for p in ((190, 191, 192, 193) if sync else (190,)):
                        cases.append(dict(method=m, colors=n, perLine=4, phase=p, sync=sync, sprites=spr, move=0))
    for c in cases:
        b.set(**c)
        m, sync, spr, n = c['method'], c['sync'], c['sprites'], c['colors']
        name = '%-13s N %2d phase %3d %-6s %-7s' % (METHODS[m], n, c['phase'], 'sync' if sync else 'direct', 'sprites' if spr else 'backgr.')
        want = expected(m, n, c['perLine'], c['phase'], sync, spr)
        first = RULER_LINE if m < 2 else b.peek('_cutLine') - 1
        off = []
        for _ in range(3):
            got = b.frame()
            if b.peek('_tooEarly'):
                off.append('too early')
                break
            # a VBlank follows the run: its 32 colours are not the run's
            run = [w for w in got if w[1] == first and w[0] <= want[-1][0] + LINE]
            if [w[2] for w in run] != [w[1] for w in want]:
                off.append('writes %s' % [w[2] for w in run][:8])
                break
            late = {r[0] - w[0] for r, w in zip(run, want)}
            if late != {0}:
                off.append('off by %s cycles' % sorted(late))
        if m >= 2 and not off:
            last = b.peek('_lastWrite', 'w')
            if last != want[-1][0]:
                off.append('the ROM says the last is at %d, not %d' % (last, want[-1][0]))
        if off:
            bad += 1
            print('  %s  OFF: %s' % (name, '; '.join(off)))
    print('  %d cases, %s' % (len(cases), 'every write at the cycle the ROM says' if not bad else '%d off' % bad))

    # the cut moving, both ways: always on the line it is for, the CRAM whole after it and back after the VBlank
    b.set(method=4, colors=14, phase=195, sync=1, sprites=1, move=1)
    lines, wrong = set(), 0
    for _ in range(260):
        aimed = b.peek('_lc_c3') + 10
        b.sms.log.clear()
        b.frames(1)
        got = [w for w in b.sms.log if w[1] is not None and w[1] > 7 and w[0] <= 195 + 3 * LINE]
        run, colours = [w for w in got if w[2] == 'reg1'], [w for w in got if w[2] != 'reg1']
        if len(run) != 2 or run[0][0] != 195 or run[1][0] != 195 + 2 * LINE or [w[2] for w in colours] != list(range(18, 32)):
            wrong += 1
        else:
            lines.add(run[0][1] + 1)
    print('  moving: lines %d-%d, %d of them, %d frames wrong' % (min(lines), max(lines), len(lines), wrong))
    bad += wrong
    bad += check_maps(b)
    print('all as counted' if not bad else '%d off' % bad)
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
