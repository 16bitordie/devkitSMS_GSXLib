"""When the VDP carries out the colours the CPU writes: a model of the free
accesses of a line in mode 4, and the proof that it is the console's.

    python slots.py

A line has 171 accesses to the VRAM, 2 pixels (4/3 cycles) each. The CPU's
writes, CRAM's too, wait for one of the few the VDP leaves free (the order is
Mask of Destiny's, from a Mega Drive in mode 4 with a logic analyser:
https://www.smspower.org/forums/16485-GenesisMode4VRAMTiming). From the
horizontal sync on:

    0-2      free
    3-14     sprites 4-7 of the next line
    15-16    free
    17-24    sprites' lines
    25-152   the picture, one free every 16: 26, 42... 138
    153-156  free
    157-168  sprites 0-3 of the next line
    169-170  free

A write goes into the first free one that comes SETUP cycles after it, or
later. If the next write comes before that, the one waiting is lost: the new
one goes in its place, at the same time, and the address goes on by one, not
two. And if it comes in the last RACE cycles before it, it is taken for
another write as well: the entry after is skipped, its colour as it was.

Phases are the maps' (README.md): cycles from the V counter's edge, on the
line before the cut."""

SLOT = 4 / 3
LINE = 171
FREE = [0, 1, 2, 15, 16] + list(range(26, 139, 16)) + [153, 154, 155, 156, 169, 170]

# fitted on a Master System 2: the phase of access 153, and the two times
CONSOLE = dict(first=189.9, setup=4.75, race=2.0)


def free_phases(first, lines=2):
    """the free accesses' phases, from the line before the cut's to the end of the one after"""
    return sorted(first + (s - 153 + LINE * k) * SLOT for k in range(-1, lines + 1) for s in FREE)


def run(phases, first, setup, race):
    """colours written at these phases -> what each palette entry ends with (the write's number, or None), and when"""
    frees = free_phases(first)
    out, waiting = [], []                   # waiting: [number, when it is done], one or two
    for i, t in enumerate(phases):
        while waiting and waiting[0][1] <= t:
            out.append(tuple(waiting.pop(0)))
        done = next(f for f in frees if f >= t + setup)
        if not waiting:
            waiting = [[i, done]]
        elif len(waiting) == 1:
            waiting[0][0] = i
            if t > waiting[0][1] - race:
                waiting.append([None, done])
        else:
            waiting[1][0] = i
    out += [tuple(w) for w in waiting]
    return out + [(None, None)] * (len(phases) - len(out))


def rows(phase, spacing, colors=3, **vdp):
    """a MAP COLOURS screen, as letters: yellow, white, red, blue for none"""
    return [''.join('B' if n is None else 'YWR'[n] for n, _ in run([p + i * spacing for i in range(colors)], **vdp))
            for p in range(phase, phase + 32)]


def spread(*runs):
    return [r for r, n in runs for _ in range(n)]


# read off the photos of screens 12-15 (2026-12-31)
SEEN = {
    (172, 16): spread(('WBR', 2), ('YRB', 6), ('YWR', 10), ('WRB', 4), ('WBR', 2), ('YRB', 6), ('YWR', 2)),
    (204, 16): spread(('YWR', 8), ('WRB', 5), ('WBR', 1), ('YWR', 10), ('YRB', 3), ('WRB', 2), ('YRB', 3)),
    (172, 20): spread(('YWR', 18), ('WBR', 2), ('YRB', 2), ('YWR', 10)),
    (204, 20): spread(('YWR', 8), ('WBR', 2), ('YWR', 10), ('YRB', 6), ('YWR', 6)),
}


def clean(phases, end, start, **vdp):
    """every colour in, and none carried out while the picture is drawn: end and start are its last and first phases"""
    done = run(phases, **vdp)
    return all(n == i and end <= at < start for i, (n, at) in enumerate(done))


if __name__ == '__main__':
    for (phase, spacing), seen in SEEN.items():
        got = rows(phase, spacing, **CONSOLE)
        off = ['%d: model %s, seen %s' % (phase + i, g, s) for i, (g, s) in enumerate(zip(got, seen)) if g != s]
        print('phases %d-%d, %d apart: %d of 32 rows as on the console%s' % (phase, phase + 31, spacing, 32 - len(off), ''.join('\n  ' + o for o in off)))
