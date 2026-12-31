"""GSXStrips v2 (GSXLib/src/GSXStrips.c), modelled in Python integer for
integer: what GSL_stripsInit makes of a table, and what each
GSL_stripsUpdate / GSL_stripsVBlank leaves for the line interrupt."""

V2, GRADIENT, WAVE, HALF, TAPER, COLORS = 0xF2, 4, 8, 16, 32, 64
TWO = 0x80                      # with a cut's entry: only its first two colours change
COLOR_LINES = 11                # lines a cut takes at the most: 3 colours each, 32 entries
COLOR_ROOM = 240                # bytes of RAM for all the colours
CUT_FIRST = 4                   # the first line a cut can be on
PER_LINE = GRADIENT | WAVE
WAVE_ROOM, WAVE_PX = 512, 256   # the waves' RAM, and what a plain wave's px take of it
TURN = 128                      # the steps of a turn a tapered wave's px go by
TAPER_VALUES_MAX = 127
STEP_MOST = 8
IRQS_MAX = 128
QS = [0, 3, 6, 9, 12, 16, 19, 22, 25, 28, 31, 34, 37, 40, 43, 46, 49, 51, 54, 57,
      60, 63, 65, 68, 71, 73, 76, 78, 81, 83, 85, 88, 90, 92, 94, 96, 98, 100,
      102, 104, 106, 107, 109, 111, 112, 113, 115, 116, 117, 118, 120, 121, 122,
      122, 123, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127]
OK, BAD_COUNT, BAD_ROWS, BAD_MODE, BAD_WAVE, TOO_MANY, NO_ISR, BAD_COLORS, BAD_MOVE = range(9)


def s16(v):
    v &= 0xFFFF
    return v - 0x10000 if v >= 0x8000 else v


def motion(mode, speed):
    if mode == 0:
        return speed, 0
    return (0 if mode == 1 else 0x100), speed


def table_size(t):
    if t[0] != V2:
        return 1 + 4 * t[0]
    size = 2
    for _ in range(t[1] if t[1] <= 16 else 0):
        if size + 1 >= len(t):
            break                       # one that makes no sense: refused before its end
        flags = t[size + 1]
        size += 4 + (2 if flags & GRADIENT else 0) + (4 if flags & WAVE else 0) + (1 if flags & TAPER else 0)
        if flags & COLORS and size < len(t):
            size += 1 + 4 * t[size]
    return size


def taper_steps(top, bottom, n, per_sample):
    """a tapered wave's px, a row of its n values for each step of a turn (an
    even one: the second half is the first, negated)"""
    w_top, w_bottom = (top * 2048 + 63) // 127, (bottom * 2048 + 63) // 127
    step = (abs(w_bottom - w_top) * 128) // (n - 1)
    if w_bottom < w_top:
        step = -step
    rows = []
    for q in range(TURN):
        row, w, at = [], w_top * 128 + 64, 0x80
        for i in range(n):
            height = w_bottom if i == n - 1 else w >> 7     # in 2048ths of 127 px
            p = ((at >> 8) + q * (256 // TURN)) & 255
            sine = QS[64 - (p & 63)] if p & 64 else QS[p & 63]
            px = ((height * sine >> 8) + 4) >> 3
            row.append(-px if p & 128 else px)
            w += step
            at = (at + per_sample) & 0xFFFF
        rows.append(row)
    return rows


def taper_room(top, bottom, n):
    """the bytes of the waves' RAM it takes: the step it is at, the list of
    changes that comes next, and the first; the px of each value; a byte for
    each px a value gains and loses in half a turn - twice the px it reaches -
    and one at the end of each step's"""
    w_top, w_bottom = (top * 2048 + 63) // 127, (bottom * 2048 + 63) // 127
    step = (abs(w_bottom - w_top) * 128) // (n - 1)
    w, changes = w_top * 128 + 64, 0
    for i in range(n):
        height = w_bottom if i == n - 1 else w >> 7
        changes += 2 * (((height * 127 >> 8) + 4) >> 3)
        w += step if w_bottom >= w_top else -step
    return 5 + n + TURN // 2 + changes


class Strips:
    def __init__(self):
        self.count = 0              # stripCount: 0, nothing runs
        self.showing = None
        self.filling = None
        self.filled = False

    # ---- GSL_stripsInit, but for its closing GSL_stripsUpdate --------------
    def init(self, t):
        self.count = 0
        r = self.read(t)
        if r == OK:
            r = self.set_up_values()
        if r == OK:
            r = self.set_up_steps()
        if r == OK:
            r = self.set_up_colors()
        if r == OK:
            self.schedule()
        if r or not self.irqs:
            self.count = 0
            return r
        self.x = 0
        self.stale = 2
        self.filled = False
        self.filling, self.showing = [0] * (IRQS_MAX + 3), [0] * (IRQS_MAX + 3)
        return OK

    def read(self, t):
        v2 = t[0] == V2
        i = 1 if v2 else 0
        n = t[i]
        i += 1
        if n == 0 or n > (16 if v2 else 8):
            return BAD_COUNT
        strips, last, waves = [], 0, 0
        for k in range(n):
            if v2:
                line = t[i]
            else:
                if t[i] >= 24:
                    return BAD_ROWS
                line = t[i] * 8
            flags = t[i + 1]
            speed = s16(t[i + 2] | t[i + 3] << 8)
            i += 4
            if (line != 0) if k == 0 else (line <= last or line >= 192):
                return BAD_ROWS
            allowed = (3 | PER_LINE | HALF | TAPER | COLORS) if v2 else 3
            if flags & 3 == 3 or flags & ~allowed & 0xFF or flags & (TAPER | WAVE) == TAPER:
                return BAD_MODE
            last = line
            f, d = motion(flags & 3, speed)
            s = {'line': line, 'flags': flags, 'factor': f, 'drift': d, 'dF': 0, 'dD': 0, 'wave': None}
            if flags & GRADIENT:
                f2, d2 = motion(flags & 3, s16(t[i] | t[i + 1] << 8))
                i += 2
                s['dF'], s['dD'] = s16(f2 - f), s16(d2 - d)
            if flags & WAVE:
                amp, length, crest = t[i], t[i + 1], s16(t[i + 2] | t[i + 3] << 8)
                end = t[i + 4] if flags & TAPER else amp
                if amp | end == 0 or amp > 31 or end > 31 or length < 2:
                    return BAD_WAVE
                if waves == 2:
                    return TOO_MANY
                lut = []
                for j in range(256):
                    sine = QS[64 - (j & 63)] if j & 64 else QS[j & 63]
                    px = (sine * amp + 63) // 127
                    lut.append((-px) & 0xFF if j & 128 else px)
                per_sample = ((131072 if flags & HALF else 65536) // length) & 0xFFFF
                mag = (abs(crest) * 256 // length) & 0xFFFF
                s['wave'] = {'lut': lut, 'phase': 0, 'perSample': per_sample,
                             'perFrame': (-mag) & 0xFFFF if crest > 0 else mag,
                             'taper': (amp, end) if flags & TAPER else None, 'steps': None, 'back': False}
                if flags & TAPER and s['wave']['perFrame'] & 0x8000:
                    # it goes round the shorter way: its phase, negated
                    s['wave']['perFrame'] = -s['wave']['perFrame'] & 0xFFFF
                    s['wave']['back'] = True
                waves += 1
                i += 5 if flags & TAPER else 4
            s['colors'] = None
            if flags & COLORS:
                m, i = t[i], i + 1
                if not 1 <= m <= COLOR_LINES or k and (line < CUT_FIRST or not strips[0]['colors']):
                    return BAD_COLORS
                s['colors'] = [list(t[i + 4 * j:i + 4 * j + 4]) for j in range(m)]
                i += 4 * m
                for e in s['colors']:
                    if e[0] & 0x60 or e[0] & 31 > 29 or e[0] & TWO and (m > 1 or not k):
                        return BAD_COLORS
                s['two'] = bool(s['colors'][0][0] & TWO)
                for e in s['colors']:
                    e[0] &= 31
            strips.append(s)
        self.strips = strips
        self.count = n
        return OK

    def ends(self):
        """the line past each strip's last"""
        return [s['line'] for s in self.strips[1:]] + [192]

    def value_lines(self):
        """the lines the scroll changes on, below line 0, down the screen"""
        out = []
        for s, end in zip(self.strips, self.ends()):
            step = (2 if s['flags'] & HALF else 1) if s['flags'] & PER_LINE else end - s['line']
            lines = range(s['line'], end, step)
            s['samples'] = len(lines)
            out += [v for v in lines if v]
        return out

    def set_up_values(self):
        if len(self.value_lines()) > IRQS_MAX:
            return TOO_MANY
        for s in self.strips:
            s['span'] = s['samples'] - 1 if s['flags'] & GRADIENT else 0
        room = WAVE_ROOM - WAVE_PX * sum(1 for s in self.strips if s['wave'] and not s['wave']['taper'])
        for s in self.strips:
            w = s['wave']
            if w and w['taper']:
                if s['samples'] < 2:
                    s['wave'] = None        # nothing to taper over: no wave
                    continue
                if s['samples'] > TAPER_VALUES_MAX:
                    return TOO_MANY
                w['steps'] = taper_steps(*w['taper'], s['samples'], w['perSample'])
                room -= taper_room(*w['taper'], s['samples'])
                if room < 0:
                    return TOO_MANY
        return OK

    def set_up_colors(self):
        """the cuts' runs of lines: a cut writes a line of colours at the end of
        each line from the one before its strip's first on. One that starts on
        the line after another's last, or on the next, is one run with it, that
        line between writing the last colours of the one before again"""
        for s in self.strips:
            s['run'] = s['held'] = None
        cuts = [s for s in self.strips[1:] if s['colors']]
        room = 1 + 4 * len(self.strips[0]['colors']) if self.strips[0]['colors'] else 0
        run = None
        for k, s in enumerate(cuts):
            n = len(s['colors'])
            nxt = cuts[k + 1]['line'] if k + 1 < len(cuts) else 192
            if s['line'] + n > nxt:
                return BAD_COLORS           # the next would start before its last colours
            joins = k + 1 < len(cuts) and nxt < s['line'] + n + 2
            if run is None:
                run = s
                s['run'] = []
            s['lines'] = [list(e) for e in s['colors']]
            if joins:
                s['lines'] += [list(s['colors'][-1]) for _ in range(nxt - s['line'] - n)]
            run['run'].append(s)
            room += 5 * len(s['lines'])
            if room + 1 > COLOR_ROOM:
                return TOO_MANY
            if not joins:
                run = None
                room += 1
        self.top = [list(e) for e in self.strips[0]['colors']] if self.strips[0]['colors'] else []
        # the strips that start on a line a run writes the scroll of: they
        # stay where they are from it
        free = 1
        for s in self.strips[1:]:
            s['bound'] = s['line'] < free
            if s['run']:
                free = s['line'] + self.length(s) + 1
        return OK

    def goes_on(self):
        """the last strip would have a value on line 192"""
        s = self.strips[-1]
        return bool(s['flags'] & PER_LINE) and (not s['flags'] & HALF or s['line'] % 2 == 0)

    @staticmethod
    def length(s):
        return sum(len(c['lines']) for c in s['run'])

    def schedule(self):
        """the frame's interrupts: each a line, what it is, and the lines
        whose scroll it writes (None: the one already on)"""
        values = self.value_lines()
        ends = self.ends()
        its, held = [], set()
        for k, s in enumerate(self.strips):
            if not s['run']:
                continue
            y, n = s['line'], self.length(s)
            sync = y - 1 in values
            if s['two'] and n == 1 and not sync and ends[k] >= y + 2 and (
                    not s['flags'] & PER_LINE or s['flags'] & HALF):
                its.append((y - 1, 'pair', [y], s))
                held.add(y)
                continue
            # it writes the scroll of the line after its last too
            held |= set(range(y, y + n + 1))
            if sync:
                held.add(y - 1)
            its.append((y - 2, 'sync', [y - 1] if sync else [], s))
            its.append((y - 1, 'run', [v if v in values else None for v in range(y, y + n)]
                        + [v for v in (y + n,) if v in values or v == 192 and self.goes_on()], s))
        its += [(v - 1, 'line', [v], None) for v in values if v not in held]
        its.sort(key=lambda i: i[0])
        self.leading = self.middle = 0
        self.its, self.lines, self.irqs = [], [], 0
        if not its:
            return
        first = its[0][0]
        r = max(0, first - 3) // 2
        if first >= 2:
            its = [(r, 'line', [None], None), (2 * r + 1, 'line', [None], None)] + its
            self.leading = 2
        elif first == 1:
            its = [(0, 'line', [None], None)] + its
            self.leading = 1
        elif len(its) < 2 or its[1][0] != 1:
            its = [its[0], (1, 'line', [None], None)] + its[1:]
            self.middle = 1
        self.its = its
        self.lines = [i[0] for i in its]
        self.irqs = self.leading + self.middle + len(values)    # the values in a table
        self.count_start = r
        # each interrupt's count write, or None: the count the run-out after
        # next reloads with, written where it changes, by the last before a
        # cut's, by a cut's, and by the last of all
        self.counts, reg = [], r
        for k, it in enumerate(its):
            c = self.lines[k + 2] - self.lines[k + 1] - 1 if k + 2 < len(its) else 255
            forced = it[1] != 'line' or k + 1 == len(its) or its[k + 1][1] in ('sync', 'pair')
            self.counts.append(c if c != reg or forced else None)
            reg = c

    def move(self, first, count, line):
        """GSL_stripsMove: strips first.. on to line, count of them, the
        distances between them kept"""
        n = len(self.strips)
        if not self.count or not first or not count or first + count > n:
            return BAD_MOVE
        was = [s['line'] for s in self.strips]
        moved = range(first, first + count)
        now = [(v + line - was[first]) & 255 if k in moved else v for k, v in enumerate(was)]
        free = 1
        for k in range(1, n):
            s = self.strips[k]
            if now[k] <= now[k - 1] or now[k] >= 192:
                return BAD_MOVE
            if s['bound']:
                if (k in moved) != (k - 1 in moved):
                    return BAD_MOVE
            elif now[k] < free or s['run'] and (now[k] < CUT_FIRST or now[k] == free):
                return BAD_MOVE
            if s['run']:
                free = now[k] + self.length(s) + 1
        if free > 193:
            return BAD_MOVE
        for s in (self.strips[first - 1], self.strips[first + count - 1]):
            # their heights change: not a gradient's, nor a tapered wave's
            if s['flags'] & GRADIENT or s['flags'] & TAPER:
                return BAD_MOVE
        for s, v in zip(self.strips, now):
            s['line'] = v
        if len(self.value_lines()) > IRQS_MAX:
            for s, v in zip(self.strips, was):
                s['line'] = v
            self.value_lines()
            return BAD_MOVE
        self.schedule()
        self.stale = 2
        self.filled = False         # a frame filled before the move isn't shown
        return OK

    def set_color(self, strip, entry, color):
        """GSL_stripsSetColor: how many of the strip's colours it changed"""
        if not self.count or strip >= len(self.strips) or not self.strips[strip]['colors']:
            return 0
        n = 0
        for e in self.top if strip == 0 else self.strips[strip]['lines']:
            if 0 <= entry - e[0] < 3:
                e[1 + entry - e[0]] = color
                n += 1
        return n

    def set_up_steps(self):
        self.moving = False
        g = 0
        for s in self.strips:
            s['pSteps'] = [(m * s['factor'] + s['drift']) & 0xFFFF for m in range(-STEP_MOST, STEP_MOST + 1)]
            if s['drift']:
                self.moving = True
            span = s['span']
            if span:
                if g == 8:
                    return TOO_MANY
                qs, rs = [], []
                for m in range(-STEP_MOST, STEP_MOST + 1):
                    delta = m * s['dF'] + s['dD']
                    qs.append((delta // span) & 0xFFFF)
                    rs.append(delta % span)
                s['qSteps'], s['rSteps'] = qs, rs
                if s['dD']:
                    self.moving = True
                g += 1
            if s['wave'] and s['wave']['perFrame']:
                self.moving = True
            s['at'] = s['quot'] = s['rem'] = 0
        return OK

    # ---- a frame ----------------------------------------------------------
    def update(self, x):
        if not self.count:
            return
        moved = (x - self.x) & 0xFFFF
        whole = x - self.x          # a jump: the whole way, both x 0..65535
        self.x = x
        if not self.moving:
            if moved:
                self.stale = 2
            elif not self.stale:
                return
            self.stale -= 1
        if (moved + STEP_MOST) & 0xFFFF > 2 * STEP_MOST:
            self.jump(whole)
        elif moved or self.moving:
            self.step((moved + STEP_MOST) & 0xFFFF)
        self.fill()

    def step(self, k):
        for s in self.strips:
            s['at'] = (s['at'] + s['pSteps'][k]) & 0xFFFF
            if s['span']:
                r = s['rem'] + s['rSteps'][k]
                if r >= s['span']:
                    r -= s['span']
                    s['quot'] = (s['quot'] + 1) & 0xFFFF
                s['rem'] = r
                s['quot'] = (s['quot'] + s['qSteps'][k]) & 0xFFFF
            if s['wave']:
                s['wave']['phase'] = (s['wave']['phase'] + s['wave']['perFrame']) & 0xFFFF

    def jump(self, moved):
        for s in self.strips:
            s['at'] = (s['at'] + ((moved * s['factor']) & 0xFFFF) + s['drift']) & 0xFFFF
            if s['span']:
                m = 65536 * s['span']
                d = (s['quot'] * s['span'] + s['rem'] + moved * s['dF'] + s['dD']) % m
                s['quot'], s['rem'] = d // s['span'], d % s['span']
            if s['wave']:
                s['wave']['phase'] = (s['wave']['phase'] + s['wave']['perFrame']) & 0xFFFF

    def fill(self):
        buf = self.filling
        out = self.leading
        for s in self.strips:
            if not s['flags'] & PER_LINE:
                buf[out] = (-(s['at'] >> 8)) & 0xFF
                out += 1
                continue
            n = s['samples']
            acc = (255 - s['at']) & 0xFFFF
            if s['span']:
                vals = self.gradient(acc, s['quot'], ((s['rem'] << 8) // s['span']) & 0xFF, n - 1)
                vals.append((-(((s['at'] + s['quot'] * s['span'] + s['rem']) & 0xFFFF) >> 8)) & 0xFF)
            else:
                vals = self.gradient(acc, 0, 0, n)
            w = s['wave']
            if w and w['steps']:
                # the step of the turn nearest its phase
                step = (((w['phase'] >> 8) + 1) & 255) >> 1
                row = w['steps'][-step & (TURN - 1) if w['back'] else step]
                for i in range(n):
                    vals[i] = (vals[i] - row[i]) & 0xFF
            elif w:
                for i in range(n):
                    vals[i] = (vals[i] - w['lut'][((w['phase'] + i * w['perSample']) & 0xFFFF) >> 8]) & 0xFF
            buf[out:out + n] = vals
            out += n
        for i in range(self.leading):
            buf[i] = buf[self.leading]
        if self.middle:
            buf[3:self.irqs + 1] = buf[2:self.irqs]
            buf[2] = buf[1]
        self.filled = True

    @staticmethod
    def gradient(acc, quot, frac, count):
        vals, sub = [], 0
        for _ in range(count):
            vals.append(acc >> 8)
            sub += frac
            carry = sub >> 8
            sub &= 0xFF
            acc = (acc - quot - carry) & 0xFFFF
        return vals

    def ideal_errors(self, x, updates):
        """The values just filled against the ideal, worked out on their own
        from the table: each line's position the window's x times its factor
        plus its drift times the updates since init - a gradient's lines in
        proportion between its top and its last, floored - and a wave's px
        A sin(2 pi phase), A a tapered one's height there. Top and last lines
        exact, those between within a px (the sums' fractions), a wave within
        a px. -> problems"""
        import math
        out, errs = self.leading, []
        # the chain's middle dummy (a strip on line 1, the next not on 2) has
        # a slot of its own in the table: the values are the rest
        buf = self.filling[:2] + self.filling[3:] if self.middle else self.filling
        for k, s in enumerate(self.strips):
            f0, d0 = s['factor'], s['drift']
            top = x * f0 + updates * d0
            if not s['flags'] & PER_LINE:
                want = (-((top & 0xFFFF) >> 8)) & 0xFF
                if buf[out] != want:
                    errs.append("strip %d: %d, not %d" % (k, buf[out], want))
                out += 1
                continue
            n, span = s['samples'], s['span']
            spread = x * s['dF'] + updates * s['dD']
            w = s['wave']
            for i in range(n):
                pos = top + (spread * i // span if span else 0)
                ideal = (-((pos & 0xFFFF) >> 8)) & 0xFF
                tol = 0 if (i == 0 or i == span) and not w else 1
                if w:
                    ph = ((-w['phase'] if w['back'] else w['phase']) + i * w['perSample']) & 0xFFFF
                    if w['steps']:
                        # its height in proportion too, both ends exact
                        a, b = w['taper']
                        amp = a + (b - a) * i / (n - 1)
                    else:
                        amp = round(max(abs(v if v < 128 else v - 256) for v in w['lut']))
                    ideal = (ideal - round(amp * math.sin(2 * math.pi * ph / 65536))) & 0xFF
                    tol = 3
                got = buf[out + i]
                if min((got - ideal) & 0xFF, (ideal - got) & 0xFF) > tol:
                    errs.append("strip %d line %d: %d, ideal %d" % (k, s['line'] + i * (2 if s['flags'] & HALF else 1),
                                                                     got, ideal))
            out += n
        return errs

    def vblank(self):
        """GSL_stripsVBlank -> what the frame it arms does, or None: the
        VBlank's scroll, count and colours, then each interrupt's line, what
        it is, its count (or None), the scrolls it writes, and its colours, a
        line each"""
        if not self.count:
            return None
        if self.filled:
            self.showing, self.filling = self.filling, self.showing
            self.filled = False
            self.shown = self.its, self.counts, self.count_start
        its, counts, start = self.shown
        out, at = [], 1
        last = self.showing[0]
        for (line, what, lines, s), c in zip(its, counts):
            scrolls = []
            for v in lines:
                if v == 192:
                    scrolls.append(None)    # whatever: no line shows it
                    continue
                if v is not None or what == 'line':
                    last = self.showing[at]
                    at += 1
                scrolls.append(last)
            colors = [list(e) for cut in s['run'] for e in cut['lines']] if what in ('run', 'pair') else []
            if what == 'pair':
                colors = [colors[0][:3]]
            out.append((line, what, c, scrolls, colors))
        return {'scroll': self.showing[0], 'count': start, 'colors': [list(e) for e in self.top], 'its': out}
