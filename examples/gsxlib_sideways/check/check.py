"""The sideways-only modules against the full ones, headless.

    python check.py

For each metatile size, this example's two ROMs (make first):
gsxlib_sideways_mtN.sms runs GSXLib_MTN_H.rel on the map cut to one screen,
gsxlib_sideways_mtN_full.sms runs GSXLib_MTN.rel on it padded. Both play the
same pad, round by round of the main loop, on ONIKIRI's smsprof (set SMSPROF to
the folder of its smsprof.py, tools/profile; it needs the z80 package: pip
install z80): scrolls both ways at 1 and 8 px a frame, against both ends of the
map, and jumps that redraw the screen. At the start of every round it takes
what the screen shows - the name table's rows 0-23 but a column wholly under
the left 8 px mask, the palette and the scroll registers - and the two ROMs must
show the same at every round, with the window's x (the engine's) where the pad
puts it, worked out here from the pad alone. It also times GSL_scroll and
GSL_VBlank, with a
column and without, and the redraws: each from its call to the band colour set
after it (SMS_setBackdropColor), the redraws to the display turned back on."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
EXAMPLE = os.path.dirname(HERE)
NT = 0x3800
RIGHT, LEFT, K1, K2 = 0x08, 0x04, 0x10, 0x20

# the pad, round by round: (rounds, keys). x goes 0 -> 120 -> 600 -> 540 -> 220, jumps to 471, runs into the right
# end (768) and stays there, 748, jumps to 230, runs into the left end (0), 50, jumps to 301, runs to the right end.
SCRIPT = [(10, 0), (120, RIGHT), (60, RIGHT | K1), (60, LEFT), (40, LEFT | K1), (2, K2), (8, 0),
          (100, RIGHT | K1), (20, LEFT), (2, K2), (8, 0), (100, LEFT | K1), (50, RIGHT), (2, K2), (8, 0),
          (60, RIGHT | K1)]
ROUNDS = sum(n for n, _ in SCRIPT)
COLUMN = 1000           # a GSL_VBlank that costs more wrote a column
X_MAX = 1024 - 256      # the map is 1024 px wide at every metatile size
JUMP = 251


def pad_for(k):
    for n, keys in SCRIPT:
        if k < n:
            return keys
        k -= n
    return 0


def expected_x():
    """the window's x at the start of each round, worked out from the pad alone, as main.c means it"""
    xs, x, previous = [], 0, 0
    for k in range(ROUNDS + 1):
        xs.append(x)
        keys = pad_for(k)
        pressed = keys & ~previous
        previous = keys
        speed = 8 if keys & K1 else 1
        if pressed & K2:
            x = (x + JUMP) % (X_MAX + 1)
        elif keys & LEFT:
            x -= min(speed, x)
        elif keys & RIGHT:
            x += min(speed, X_MAX - x)
    return xs


def smsprof():
    where = os.environ.get('SMSPROF')
    if not where or not os.path.isfile(os.path.join(where, 'smsprof.py')):
        sys.exit("set SMSPROF to the folder of ONIKIRI's smsprof.py (its tools/profile)")
    sys.path.insert(0, where)
    import smsprof as sp
    return sp


SP = smsprof()


class Vdp(SP.Sms):
    """smsprof's Master System with the VDP's name table, palette and registers kept, from the port writes"""

    def __init__(self, rom):
        super().__init__(rom)
        self.vram = bytearray(0x4000)
        self.cram = bytearray(32)
        self.vregs = [0] * 16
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
                if self.code == 2:
                    self.vregs[value & 0x0F] = self.low
                self.low = None
        elif (port & 0xC1) == 0x80:
            self.low = None
            if self.code == 3:
                self.cram[self.addr & 31] = value
            else:
                self.vram[self.addr & 0x3FFF] = value
            self.addr = (self.addr + 1) & 0x3FFF
        super()._output(port, value)

    def shown(self):
        """what the screen shows: rows 0-23 (the vertical scroll is 0), but the column wholly under the left 8 px
        mask when there is one - the background shows shifted right by register 8, so column c starts at screen
        px (8c + R) mod 256 - the palette, and the scroll registers"""
        nt = bytearray(self.vram[NT:NT + 24 * 64])
        r = self.vregs[8]
        if self.vregs[0] & 0x20 and r % 8 == 0:
            c = ((256 - r) % 256) // 8
            for row in range(24):
                nt[row * 64 + c * 2] = nt[row * 64 + c * 2 + 1] = 0
        return bytes(nt), bytes(self.cram), self.vregs[8], self.vregs[9]


def run(rom):
    sms = Vdp(rom)
    names = ['_Input_update', '_GSL_scroll', '_GSL_VBlank', '_SMS_setBackdropColor', '_GSL_refreshVDP',
             '_SMS_VDPturnOnFeature']
    addr = {sms.syms[n]: n for n in names}
    window_x = sms.syms['_GSL_RAM'] + 27            # the engine's GSL_X
    screens, xs, scroll, vblank, redraws = [], [], [], [], []
    started = {}
    done = [0]
    for event, what, now in sms.frames(ROUNDS + 60, lambda f: pad_for(done[0]), breakpoints=tuple(addr)):
        if event != 'bp':
            continue
        n = addr[what]
        if n == '_Input_update':
            screens.append(sms.shown())
            xs.append(sms.peek(window_x, 'w'))
            done[0] += 1
            if done[0] > ROUNDS:
                break
        elif n in ('_GSL_scroll', '_GSL_VBlank', '_GSL_refreshVDP'):
            started[n] = now
        elif n == '_SMS_setBackdropColor':
            if '_GSL_scroll' in started:
                scroll.append(now - started.pop('_GSL_scroll'))
            elif '_GSL_VBlank' in started:
                vblank.append(now - started.pop('_GSL_VBlank'))
        elif n == '_SMS_VDPturnOnFeature' and '_GSL_refreshVDP' in started:
            redraws.append(now - started.pop('_GSL_refreshVDP'))
    return screens, scroll, vblank, redraws, xs


def mean(values, ks):
    return sum(values[k] for k in ks) / len(ks) if ks else 0


def main():
    failed = False
    want = expected_x()
    print(f'{ROUNDS} rounds each, the pad the same; x goes {min(want)}..{max(want)}')
    print(f'{"":20s} {"screens":>8s} {"scroll, column":>15s} {"VBlank, column":>15s} {"scroll, none":>13s} '
          f'{"VBlank, none":>13s} {"redraws":>9s}')
    for mt in (2, 4, 8):
        full = run(os.path.join(EXAMPLE, f'gsxlib_sideways_mt{mt}_full.sms'))
        side = run(os.path.join(EXAMPLE, f'gsxlib_sideways_mt{mt}.sms'))
        n = min(len(full[0]), len(side[0]))
        if n < ROUNDS:
            print(f'MT{mt}: only {n} rounds ran')
            failed = True
        bad = [k for k in range(n) if full[0][k] != side[0][k]]
        failed |= bool(bad)
        cols = [k for k in range(min(len(full[2]), len(side[2]))) if full[2][k] > COLUMN]
        none = [k for k in range(min(len(full[2]), len(side[2]))) if full[2][k] <= COLUMN]
        for name, (screens, scroll, vblank, redraws, xs) in ((f'MT{mt} full', full), (f'MT{mt} sideways-only', side)):
            off = [k for k in range(min(len(xs), len(want))) if xs[k] != want[k]]
            if off:
                failed = True
                print(f'    {name}: the window is not where the pad puts it from round {off[0]} '
                      f'(x {xs[off[0]]}, not {want[off[0]]})')
            same = f'{n - len(bad)}/{n}' if name.endswith('only') else ''
            print(f'{name:20s} {same:>8s} {mean(scroll, cols):15,.0f} {mean(vblank, cols):15,.0f} '
                  f'{mean(scroll, none):13,.0f} {mean(vblank, none):13,.0f} '
                  f'{sum(redraws) / max(1, len(redraws)):9,.0f}')
        for k in bad[:5]:
            print(f'    round {k} differs')
    print('the same screens throughout' if not failed else 'DIFFERENT')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
