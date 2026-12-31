"""examples/gsxlib_flood run headless (ONIKIRI's smsprof) with the pad on a
script - the tide by itself, the stage walked both ways, the water all the
way up and down by hand, frames that take too long, and the same with each
wave - against the model of GSXStrips (../../gsxlib_strips_test/check), frame
by frame: every line the counter runs out on, every scroll, count and colour
written and when, the moves and the colours changed.

Besides: no move refused, no frame late but those with button 1 held, the
VBlank's work over before the display starts, and how much of a frame each
part of the program takes.

    python check.py

Build the example first: it reads its .noi. smsprof is ONIKIRI's
tools/profile/smsprof.py: set SMSPROF to its folder."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, '..', '..', 'gsxlib_strips_test', 'check'))
import common                                                       # noqa: E402
import lockstep                                                     # noqa: E402

ROM = os.path.join(HERE, '..', 'gsxlib_flood.sms')
NAMES = ['a wave every 2 lines', 'a wave on every line', 'still water']
ROUND = 1500                            # frames with each
VBLANK = 69 * 228                       # cycles from the VBlank's interrupt to the display's first line


def pad(f, sp):
    f, first = f % ROUND, f < ROUND
    if f < 4 and not first:
        return sp.B2 if f < 2 else 0    # the next wave
    if f < 380:
        return sp.RIGHT if 60 < f < 300 else sp.LEFT if f >= 300 else 0
    if f < 640:
        return sp.UP | (sp.RIGHT if f & 64 else 0)
    if f < 960:
        return sp.DOWN | (sp.LEFT if f & 64 else sp.RIGHT)
    if f < 1000:
        return 0
    if f < 1200:
        return sp.B1 | sp.UP | sp.RIGHT # a frame in three
    return sp.UP | sp.LEFT if f < 1300 else sp.DOWN


def main():
    sp, sms = common.load(ROM)
    s = sms.syms
    ck = lockstep.Checker(sp, sms, common.code_spans(sms), x_of=lambda: sms.m.hl,
                          sel_of=lambda: sms.peek(s['_table']), answer_of=lambda: sms.peek(s['_answer']))
    main_, wait = s['_main'], s['_SMS_waitForVBlank']
    sat = common.return_after_call(sms, main_, s['_SMS_copySpritestoSAT'], 0x600)
    moved = common.return_after_call(sms, main_, s['_GSL_stripsMove'], 0x600)
    refused, late, vblank, levels = 0, [], 0, set()
    frame = started = 0
    busy = {}                           # by wave: the longest from a VBlank to the wait for the next
    dark = 3                            # frames to go with a wave just begun: the display off
    for kind, what, now in sms.frames(ROUND * len(NAMES), lambda f: pad(f, sp), tuple(ck.bps) + (wait, sat, moved)):
        if kind == 'int':
            frame, started = what, now
        elif kind == 'bp':
            again = ck.again
            ck.bp(what)
            sel = sms.peek(s['_table'])
            if what == s['_GSL_stripsInit']:
                dark = 3
            slow = pad(frame, sp) & sp.B1 or pad(max(0, frame - 3), sp) & sp.B1
            if ck.again > again and not slow and not dark:
                late.append(frame)
            if what == wait and not slow and not dark:
                busy[sel] = max(busy.get(sel, 0), now - started)
            elif what == sat:
                if dark:
                    dark -= 1
                else:
                    vblank = max(vblank, now - started)
            elif what == moved:
                refused += sms.m.a != 0
                levels.add(sms.peek(s['_level']))
    print(os.path.basename(ROM))
    bad = ck.print_report(NAMES)
    print("  %d moves, %d refused; the foam on lines %d to %d" % (ck.moves, refused, min(levels), max(levels)))
    print("  late frames without button 1: %s" % (late[:10] or 'none'))
    print("  the VBlank's work: %d cycles at the most, of %d" % (vblank, VBLANK))
    for i, name in enumerate(NAMES):
        print("  %-24s %d cycles of %d at the most, interrupts and all (%.0f%%)" % (
            name, busy.get(i, 0), sp.FRAME, 100 * busy.get(i, 0) / sp.FRAME))
    ok = not bad and not refused and not late and vblank < VBLANK and len(busy) == len(NAMES)
    print("all well" if ok else "SOMETHING IS OFF")
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
