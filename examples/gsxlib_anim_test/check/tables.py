"""The test ROM's animation tables: a reference encoder of the format
(ANIMATION.md section 3) and the tables it plays, each with what the check
does to it - the budget, the frames it runs, when the game launches what.

    python make_tables.py       # writes ../tables.c from TABLES
"""

from model import VERSION, ONCE, BY_GAME, SHOWN, runs_of


def word(v):
    return [v & 0xFF, (v >> 8) & 0xFF]


def pattern(pid):
    """a recognisable pattern for an id: 32 bytes"""
    return bytes(((pid * 37 + k * 11 + 5) ^ (pid >> 3)) & 0xFF for k in range(32))


def loop(durations):
    return [(d, i) for i, d in enumerate(durations)]


def pingpong(durations):
    n = len(durations)
    order = list(range(n)) + list(range(n - 2, 0, -1)) if n > 2 else list(range(n))
    return [(durations[i], i) for i in order]


def tile(tiles, frames, steps, flags=0, delay=0):
    """tiles: their numbers; frames: per frame a pattern id a tile (ids are
    patterns, equal ids equal patterns); steps: (duration, frame)"""
    return dict(kind='tile', tiles=list(tiles), frames=[list(f) for f in frames],
                steps=list(steps), flags=flags, delay=delay)


def palette(entries, frames, steps, flags=0, delay=0):
    """entries: CRAM entries 0..31 in any order; frames: per frame a colour an
    entry, in the entries' order"""
    return dict(kind='palette', entries=list(entries), frames=[list(f) for f in frames],
                steps=list(steps), flags=flags, delay=delay)


def encode(animations, version=VERSION, tiles_count=None, palettes_count=None):
    """the table: the tile animations, then the palette ones. The counts can be
    forced, for tables GSL_animInit must refuse"""
    tiles_ = [a for a in animations if a['kind'] == 'tile']
    pals = [a for a in animations if a['kind'] == 'palette']
    ordered = tiles_ + pals
    t = len(tiles_) if tiles_count is None else tiles_count
    p = len(pals) if palettes_count is None else palettes_count

    # each tile animation's tiles in VRAM order, each frame its patterns in that
    # order; each step the runs of its tiles whose pattern differs from the step
    # before's (the first step's: from the last's), and the runs of all its tiles
    for a in tiles_:
        order = sorted(range(len(a['tiles'])), key=lambda k: a['tiles'][k])
        a['sorted'] = [a['tiles'][k] for k in order]
        a['blocks'] = [b''.join(pattern(f[k]) for k in order) for f in a['frames']]
        a['all'] = runs_of(range(len(order)), a['sorted'])
        a['deltas'] = []
        for s_, (_, f) in enumerate(a['steps']):
            before, now = a['blocks'][a['steps'][s_ - 1][1]], a['blocks'][f]
            changed = [j for j in range(len(order)) if now[32 * j:32 * j + 32] != before[32 * j:32 * j + 32]]
            a['deltas'].append(runs_of(changed, a['sorted']))
    # each palette animation's entries sorted into runs, its colours with them
    for a in pals:
        order = sorted(range(len(a['entries'])), key=lambda k: a['entries'][k])
        a['sorted'] = [a['entries'][k] for k in order]
        a['frames_sorted'] = [bytes(f[k] for k in order) for f in a['frames']]
        runs = []
        for e in a['sorted']:
            if runs and runs[-1][0] + runs[-1][1] == e:
                runs[-1][1] += 1
            else:
                runs.append([e, 1])
        a['runs'] = a.get('force_runs', runs)

    def entry_size(a):
        if a['kind'] == 'tile':
            return 4 + 2 * len(a['tiles']) + 2 + 5 * len(a['steps'])
        return 5 + 2 * len(a['runs']) + 3 * len(a['steps'])

    at = 4 + 2 * len(ordered)
    starts = []
    for a in ordered:
        starts.append(at)
        at += entry_size(a)

    # runs lists, frames: each once
    run_lists, run_at = [], {}
    for a in tiles_:
        for r in [a['all']] + a['deltas']:
            key = tuple(r)
            if key not in run_at:
                run_at[key] = at
                run_lists.append(key)
                at += 1 + 2 * len(r)
    frames, frame_at = [], {}
    for a in ordered:
        for f in (a['blocks'] if a['kind'] == 'tile' else a['frames_sorted']):
            key = (a['kind'], f)
            if key not in frame_at:
                frame_at[key] = at
                frames.append(f)
                at += len(f)

    out = [version, t, p, 0]
    for s_ in starts:
        out += word(s_)
    for a in ordered:
        if a['kind'] == 'tile':
            out += [a['flags'], a['delay'], len(a['tiles']) & 0xFF, len(a['steps']) & 0xFF]
            for n in a['sorted']:
                out += word(n * 32)
            out += word(run_at[tuple(a['all'])])
            for (duration, f), delta in zip(a['steps'], a['deltas']):
                out += [duration] + word(frame_at[('tile', a['blocks'][f])]) + word(run_at[tuple(delta)])
        else:
            out += [a['flags'], a['delay'], len(a['entries']) & 0xFF, len(a['steps']) & 0xFF, len(a['runs'])]
            for first, length in a['runs']:
                out += [first, length]
            for duration, f in a['steps']:
                out += [duration] + word(frame_at[('palette', a['frames_sorted'][f])])
    for r in run_lists:
        out += [len(r)]
        for first, count in r:
            out += [first, count]
    for f in frames:
        out += list(f)
    assert len(out) == at
    return bytes(out)


def ids(base, k, frames):
    """frame by frame, k pattern ids from base: each tile its own patterns"""
    return [[base + 100 * f + j for j in range(k)] for f in range(frames)]


def rotation(colours):
    """the frames of a rotation one place up: each entry takes the next one's colour"""
    n = len(colours)
    return [[colours[(i + f) % n] for i in range(n)] for f in range(n)]


TABLES = []


def table(name, animations, frames=240, budget=255, first=0, launches=None, budgets=None, **force):
    TABLES.append(dict(name=name, blob=encode(animations, **force), frames=frames, budget=budget,
                       first=first, launches=launches or {}, budgets=budgets or {}))


table('loop', [
    tile([10, 11], ids(1000, 2, 4), loop([3, 5, 2, 4])),
    palette([1, 3, 5], rotation([0x03, 0x0C, 0x30]), loop([4, 4, 4])),
])
table('ping-pong, delay', [
    tile([20, 21, 22], ids(2000, 3, 4), pingpong([2, 3, 4, 5]), delay=7),
    palette([17, 18, 19], [[1, 2, 3], [4, 5, 6], [7, 8, 9]], pingpong([2, 6, 3]), delay=3),
])
table('once', [
    tile([30, 31], ids(3000, 2, 3), loop([4, 4, 4]), flags=ONCE),
    tile([32], ids(3100, 1, 4), pingpong([2, 2, 2, 2]), flags=ONCE, delay=5),
    palette([2], [[0x15], [0x2A]], loop([9, 9]), flags=ONCE),
], frames=80)
table('tiles that stay, frames shown twice', [
    tile([40, 41, 42, 43], [[1, 2, 3, 4], [1, 9, 3, 4], [5, 9, 3, 6]], [(3, 0), (4, 1), (2, 0), (5, 2)]),
    tile([44, 45], [[7, 8], [7, 8], [8, 7]], loop([2, 3, 4])),
    palette([4, 6], [[0x01, 0x02], [0x01, 0x02], [0x03, 0x02]], loop([3, 3, 3])),
])
table('shown', [
    tile([50, 51], ids(5000, 2, 3), loop([3, 4, 5]), flags=SHOWN),
    tile([52], ids(5100, 1, 2), loop([6, 6]), flags=SHOWN | BY_GAME),
    palette([8, 9], [[0x11, 0x22], [0x33, 0x00]], loop([5, 5]), flags=SHOWN),
], launches={20: 1})
table('by game', [
    tile([60, 61], ids(6000, 2, 3), loop([3, 4, 5]), flags=BY_GAME),
    tile([62], ids(6100, 1, 3), loop([2, 2, 2])),
    tile([63, 64], ids(6200, 2, 3), loop([4, 4, 4]), flags=BY_GAME | ONCE, delay=6),
    palette([10, 11], [[0x05, 0x0A], [0x0F, 0x14], [0x19, 0x1E]], loop([3, 3, 3]), flags=BY_GAME | ONCE),
], frames=200, launches={12: 0, 30: 3, 31: 2, 50: 0, 51: 1, 52: 3, 90: 2, 91: 2, 140: 0})
table('budget', [
    tile([70, 71], ids(7000, 2, 3), loop([4, 4, 4])),
    tile([72, 73], ids(7100, 2, 3), loop([4, 4, 4])),
    tile(range(74, 82), ids(7200, 8, 3), loop([10, 10, 10])),
    tile([82], ids(7300, 1, 4), loop([1, 1, 1, 1])),
    palette([12, 13], [[0x01, 0x02], [0x04, 0x08]], loop([2, 2])),
], frames=300, budget=3, budgets={100: 1, 140: 0, 160: 5, 200: 2})
table('the most', [
    tile([90 + 4 * a + j for j in range(4)], ids(9000 + 400 * a, 4, 2 + a % 3), loop([1 + (a + f) % 6 for f in range(2 + a % 3)]),
         delay=a)
    for a in range(16)
] + [
    palette([16 + 2 * a, 17 + 2 * a] if a < 4 else [2 * a - 7, 2 * a - 6],
            [[(a * 8 + f) & 63, (a * 8 + f + 1) & 63] for f in range(3)], loop([1 + a % 4] * 3))
    for a in range(8)
], frames=200, budget=255)
table('first tile 256', [
    tile([0, 255], ids(10000, 2, 3), loop([2, 3, 4])),
    tile([128], ids(10100, 1, 2), loop([5, 5])),
], first=256, frames=60)
table('still', [
    tile([100], ids(11000, 1, 1), loop([255])),
    tile([101], ids(11100, 1, 2), loop([255, 1]), delay=255),
    palette([14], [[0x2B]], loop([7])),
], frames=520, budget=255)
table('a long turn', [
    tile([110], ids(12000, 1, 64), pingpong([1 + f % 3 for f in range(64)])),
], frames=400)
table('patterns shared', [
    tile([120, 121], [[1, 2], [2, 1], [3, 3]], loop([2, 2, 2])),
    tile([122], [[2], [3], [1]], loop([3, 1, 2])),
], frames=60)

table('runs apart', [
    tile([205, 200, 203, 201, 202, 208], [[1, 2, 3, 4, 5, 6], [1, 9, 3, 9, 5, 9], [7, 9, 8, 4, 5, 6], [7, 2, 8, 4, 9, 6]],
         loop([2, 3, 2, 4])),
    tile([210, 212, 214], [[1, 2, 3], [4, 5, 6]], loop([3, 3])),
], frames=120, budget=2, budgets={60: 255})

# what GSL_animInit must refuse
GOOD_TILE = tile([1], ids(13000, 1, 2), loop([2, 2]))
GOOD_PALETTE = palette([3], [[1], [2]], loop([2, 2]))
table('bad version', [GOOD_TILE], frames=4, version=0xA2)
table('17 tile animations', [GOOD_TILE], frames=4, tiles_count=17)
table('9 palette animations', [GOOD_PALETTE], frames=4, palettes_count=9)
table('65 tiles', [tile(range(150, 183), ids(14000, 33, 2), loop([2, 2])),
                   tile(range(183, 215), ids(15000, 32, 2), loop([2, 2]))], frames=4)
table('65 tiles in one', [tile(range(150, 215), ids(16000, 65, 2), loop([2, 2]))], frames=4)
table('no steps', [tile([1], ids(17000, 1, 2), [])], frames=4)
table('a step of 0 ticks', [tile([1], ids(18000, 1, 2), loop([2, 0]))], frames=4)
table('an unknown flag', [tile([1], ids(19000, 1, 2), loop([2, 2]), flags=0x08)], frames=4)
table('17 entries', [palette(range(17), [[1] * 17, [2] * 17], loop([2, 2]))], frames=4)
table("runs that don't add up", [dict(GOOD_PALETTE, entries=[3, 4], frames=[[1, 1], [2, 2]],
                                      force_runs=[[3, 1]])], frames=4)
table('a bad flag on a palette one', [palette([3], [[1], [2]], loop([2, 2]), flags=0x80)], frames=4)
table('nothing at all', [], frames=4)

# one call writing a run whole and part of the next: the first run waiting moves on to that one
table('a run whole, then part of the next', [
    tile([220, 221, 222, 223, 230, 231, 232, 233], ids(20000, 8, 3), loop([5, 7, 6])),
], frames=200, budget=7, budgets={40: 4, 80: 6, 120: 9, 160: 2})
table('runs split every way', [
    tile([300, 301, 303, 304, 306, 307], ids(21000, 6, 4), loop([3, 4, 2, 5])),
    tile([310, 311, 313, 314, 316, 317], ids(22000, 6, 3), pingpong([2, 3, 4])),
    tile([320, 322, 324], ids(23000, 3, 2), loop([1, 2])),
], frames=240, budget=3, budgets={25: 5, 50: 8, 75: 2, 100: 6, 125: 4, 150: 7, 175: 10, 200: 3})
