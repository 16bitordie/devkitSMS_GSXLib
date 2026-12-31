"""Strip tables at random - good ones, and ones with something wrong - run on
the test ROM from RAM, in place of its first table: frame by frame against
the model (lockstep.py), as check.py does with its own, and patch_rom.py's
strip_table(), which an editor follows, against what GSL_stripsInit answers.
Most have colours; and strips move and colours change as they run, some moves
to where they can't.
The waves' crests move up to a sixteenth of a turn a frame, a few up to a
quarter: faster ones can take more than a frame has.

    python fuzz.py [tables] [frames each] [seed]
"""
import os
import random
import sys

import common
import lockstep
import model

TABLES = int(sys.argv[1]) if len(sys.argv) > 1 else 200
EACH = int(sys.argv[2]) if len(sys.argv) > 2 else 70
SEED = int(sys.argv[3]) if len(sys.argv) > 3 else 1
ROOM = 768          # bytes of RAM for a table: more than any takes


def strip_table():
    """patch_rom.py's strip_table, without running the rest of it"""
    src = open(os.path.join(common.FORK, 'GSXLib', 'viewer', 'patch_rom.py'), encoding='utf-8').read()
    part = {}
    exec(src[src.index('# strip tables (GSXStrips.h)'):src.index('p = argparse.ArgumentParser()')], part)
    return part['strip_table']


def W(v):
    return [v & 0xFF, (v >> 8) & 0xFF]


def color_lines(n, two=0):
    """n lines of colours, on any entries"""
    out = [n]
    for _ in range(n):
        out += [random.randrange(30) | two, *(random.randrange(64) for _ in range(3))]
    return out


def table():
    """a version 2 table: one in five with something likely to be wrong"""
    n = random.choice([1, 2, 3, 4, 5, 6, 8, 12, 16])
    lines = [0] + sorted(random.sample(range(1, 192), n - 1))
    if random.random() < .3:
        # some of them close
        for k in range(2, n):
            if random.random() < .5:
                lines[k] = lines[k - 1] + random.randint(1, 5)
        lines = [v for k, v in enumerate(lines) if v < 192 and (k == 0 or v > lines[k - 1])]
        lines = sorted(set(lines))
        n = len(lines)
    waves, out = 0, [model.V2, n]
    wrong = random.random() < .2
    room_irqs = random.choice([60, 110, 125, 200]) - n      # for the values of the strips with one a line
    # the lines of colours of each strip: what fits before the next that has
    colored = [0] * n
    if random.random() < .75:
        some = random.choice([.3, .6, 1])
        colored[0] = random.choice([1, 2, 3, 11])
        room, end = 1 + 4 * colored[0], 192
        for k in range(n - 1, 0, -1):
            if lines[k] < 4 or random.random() > some:
                continue
            most = min(end - lines[k], 11, (240 - room) // 5 - 3)
            if most < 1:
                continue
            colored[k] = min(most, random.choice([1, 1, 1, 2, 3, 5, 11]))
            joins = end < 192 and end < lines[k] + colored[k] + 2
            room += 5 * (end - lines[k] if joins else colored[k])
            end = lines[k]
    for k, line in enumerate(lines):
        end = lines[k + 1] if k + 1 < n else 192
        flags, speed = random.randrange(3), random.choice([0, 0x100, random.randint(-0x400, 0x400)])
        if random.random() < .35 and end - line <= 90:
            flags |= model.GRADIENT
        if waves < 2 and random.random() < .5 and end - line <= 100:
            flags |= model.WAVE | (model.TAPER if random.random() < .75 else 0)
            waves += 1
        if flags & model.PER_LINE and random.random() < .4:
            flags |= model.HALF
        if flags & model.PER_LINE:
            room_irqs -= (end - line) // (2 if flags & model.HALF else 1)
            if room_irqs < 0:
                waves -= bool(flags & model.WAVE)
                flags &= 3
        if colored[k]:
            flags |= model.COLORS
        if wrong and random.random() < .15:
            flags ^= random.choice([model.TAPER, model.COLORS, 0x80, 3, model.WAVE])
        out += [line if not (wrong and random.random() < .03) else random.randrange(256), flags & 0xFF, *W(speed)]
        if flags & model.GRADIENT:
            out += W(random.randint(-0x400, 0x400))
        if flags & model.WAVE:
            length = random.choice([random.randint(2, 40), random.randint(2, 255)])
            most = (0x1000 if random.random() < .9 else 0x4000) * length // 256
            crest = max(-0x8000, min(0x7FFF, random.randint(-most - 1, most + 1)))
            first = random.choice([random.randint(0, 6), random.randint(0, 31)])
            if not flags & model.TAPER:
                first = max(1, first)
            if wrong and random.random() < .1:
                first = random.choice([0, 32, 200])
            if wrong and random.random() < .05:
                length = random.choice([0, 1])
            out += [first, length, *W(crest)]
            if flags & model.TAPER:
                last = random.choice([random.randint(0, 6), random.randint(0, 31)])
                if not wrong and not first | last:
                    last = 1
                if wrong and random.random() < .1:
                    last = random.choice([0, 32, 255])
                out.append(last)
        if flags & model.COLORS:
            m = colored[k] or 1
            if wrong and random.random() < .1:
                m = random.choice([0, 9, 11, 12, 13])
            out += color_lines(m, model.TWO if m == 1 and k and random.random() < .6 else 0)
            if wrong and m and random.random() < .1:
                out[-4 * m] ^= random.choice([0x20, 0x40, 0x80, 0x1E])
    return bytes(out)


usual = [255, 0]        # the strips last moved: the first, and how many


def ask(sms, s, st):
    """a move, or a colour, for the ROM to ask for in its next frame: most of
    the moves where the strips can be"""
    n = len(st.strips)
    if n > 1 and random.random() < .6 and not sms.peek(s['_moveAsked']):
        moves = random.choice([1, 1, 2, 3])
        for m in range(moves):
            # the same as the last one moved, half the time
            if usual[0] < n and random.random() < .5:
                first, count = usual
            else:
                first = random.randrange(1, n)
                count = random.choice([1, 1, 2, n - first, random.randint(0, n)])
                usual[:] = first, count
            line = st.strips[first]['line']
            line = (line + random.choice([1, -1, 2, -2, random.randint(-40, 40)])) & 255 if random.random() < .95 \
                else random.randrange(256)
            if random.random() < .03:
                first = random.choice([0, n, 200])
            for name, v in (('_moveStrip', first), ('_moveCount', count & 255), ('_moveLine', line)):
                sms.mem[s[name] + m] = v
        sms.mem[s['_moveAsked']] = moves
    if random.random() < .1:
        late = random.randrange(100, 2500)      # of the main loop, up to ~2.5 frames
        sms.mem[s['_busy']], sms.mem[s['_busy'] + 1] = late & 255, late >> 8
    if random.random() < .3:
        k = random.randrange(n + 1)
        c = st.strips[k]['colors'] if k < n else None
        entry = random.choice(c)[0] + random.randrange(3) if c and random.random() < .8 else random.randrange(32)
        for name, v in (('_colorStrip', k), ('_colorEntry', entry), ('_colorValue', random.randrange(64)), ('_colorAsked', 1)):
            sms.mem[s[name]] = v


def main():
    random.seed(SEED)
    refuses = strip_table()
    sp, sms = common.load(camera='_camX')
    s = sms.syms
    at = (s['s__HEAP'] + 0xFF) & 0xFF00
    if at + ROOM > 0xDF00:
        sys.exit("no room for a table between the ROM's data and its stack")
    ck = lockstep.Checker(sp, sms, common.code_spans(sms), x_of=lambda: sms.peek(s['_camX'], 'w'),
                          sel_of=lambda: 0, answer_of=lambda: sms.peek(s['_answer']))
    done, frames, answers, differ, running, said = 0, 0, {}, [], None, []
    for kind, what, now in sms.frames(10 ** 9, lambda f: 0, tuple(ck.bps)):
        if kind == 'bp':
            ck.bp(what)
        if kind != 'int':
            continue
        frames += 1
        if ck.asked and not sms.peek(s['_moveAsked']):
            said += [(a, r, sms.mem[s['_moveAnswer'] + m]) for m, (a, r) in enumerate(ck.asked)
                     if sms.mem[s['_moveAnswer'] + m] != r]
            ck.asked = []
        if frames < EACH:
            if frames > 4 and frames < EACH - 4 and frames % 2 == 0 and ck.strips.count:
                ask(sms, s, ck.strips)
            continue
        frames = 0
        if running is not None:
            answer, refused = sms.peek(s['_answer']), refuses(running)[0]
            answers[answer] = answers.get(answer, 0) + 1
            if (refused is None) != (answer == 0):
                differ.append((answer, refused, running.hex()))
        if done == TABLES:
            break
        running = table()
        done += 1
        for i in range(ROOM):
            sms.mem[at + i] = running[i] if i < len(running) else 0
        sms.mem[s['_tables']], sms.mem[s['_tables'] + 1] = at & 0xFF, at >> 8
        common.select(sms, 0)
    r = ck.report.get(0, {})
    print("%d tables, %d frames checked, %d off; GSL_stripsInit answered %s; %d moves, %d of them made; %d colours; %d frames shown again" % (
        done, r.get('frames', 0), r.get('bad', 0), ', '.join('%d: %d' % a for a in sorted(answers.items())),
        ck.moves, ck.moved, ck.colored, ck.again))
    problems = [r['first']] if r.get('first') else []
    problems += ["against the ideal: %s" % (e,) for e in ck.ideal_bad[:1]]
    problems += ["GSL_stripsInit answered otherwise than the model: %s" % (e,) for e in ck.answer_bad[:1]]
    problems += ["VDP hazard: %s" % (e,) for e in ck.hazards[:1]]
    problems += ["patch_rom.py says otherwise than GSL_stripsInit: %s" % (e,) for e in differ[:1]]
    problems += ["GSL_stripsMove(%s) in the model %d, in the ROM %d" % e for e in said[:1]]
    for p in problems:
        print("  " + p)
    print("  all as modelled" if not problems else "  OFF")
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
