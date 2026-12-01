"""examples/gsxlib_strips_test run headless (ONIKIRI's smsprof) against the
Python model of GSXStrips, frame by frame (lockstep.py): each of its tables
in turn, a few hundred frames each, the camera on the ROM's own script.

    python check.py [rom] [frames per table]
"""
import os
import sys

import common
import lockstep


def main():
    rom = sys.argv[1] if len(sys.argv) > 1 else common.ROM
    frames = int(sys.argv[2]) if len(sys.argv) > 2 else 420
    sp, sms = common.load(rom, camera='_camX')
    s = sms.syms
    ck = lockstep.Checker(sp, sms, common.code_spans(sms),
                          # the ROM always passes camX (smsprof stops past the
                          # instruction it broke on: the argument may be gone)
                          x_of=lambda: sms.peek(s['_camX'], 'w'),
                          sel_of=lambda: sms.peek(s['_sel']),
                          answer_of=lambda: sms.peek(s['_answer']))
    sel, per_table = 0, 0
    for kind, what, now in sms.frames(10 ** 9, lambda f: 0, tuple(ck.bps)):
        if kind == 'int':
            per_table += 1
            if per_table == frames:
                per_table = 0
                sel += 1
                if sel == len(common.NAMES):
                    break
                common.select(sms, sel)
        elif kind == 'bp':
            ck.bp(what)
    print(os.path.basename(rom))
    return 1 if ck.print_report(common.NAMES) else 0


if __name__ == '__main__':
    sys.exit(main())
