"""GSXAnim's reference: an animation table (ANIMATION.md section 3) read and
checked as GSL_animInit checks it, and played as GSXAnim plays it - tick by
tick, VBlank by VBlank, with the budget and the queue of section 4. The
runtime must write exactly what this writes, VBlank after VBlank.

    t = Table(blob)                 # Refused: what GSL_animInit refuses
    t.verify()                      # AssertionError: what an editor got wrong
    m = Model(t, first_tile=0)
    m.vblank(255)                   # -> ([(vram address, 32 bytes)], [(cram entry, colour)], tiles waiting)
    m.update(); m.launch(number)

Nothing here needs smsprof."""

VERSION = 0xA1
TILE_ANIMATIONS_MAX = 16
PALETTE_ANIMATIONS_MAX = 8
TILES_MAX = 64          # driven by all tile animations together
ENTRIES_MAX = 16        # driven by one palette animation

ONCE, BY_GAME, SHOWN = 0x01, 0x02, 0x04
FLAGS = ONCE | BY_GAME | SHOWN

# what GSL_animInit returns
OK, BAD_VERSION, BAD_COUNT, TOO_MANY_TILES, BAD_ANIMATION = 0, 1, 2, 3, 4

STILL, DELAY, RUN = 0, 1, 2


class Refused(ValueError):
    """What GSL_animInit refuses, with the code it returns"""

    def __init__(self, code, why):
        super().__init__(why)
        self.code = code


def word(b, at):
    return b[at] | b[at + 1] << 8


def runs_of(positions, tiles):
    """positions (ascending) as runs (first, count) of tiles side by side in VRAM"""
    out = []
    for p in positions:
        if out and out[-1][0] + out[-1][1] == p and tiles[p] == tiles[p - 1] + 1:
            out[-1][1] += 1
        else:
            out.append([p, 1])
    return [tuple(r) for r in out]


class Animation:
    """One animation of a table: a tile one (places: its tiles' VRAM offsets,
    steps of (duration, frame, runs)) or a palette one (runs of CRAM entries,
    steps of (duration, frame))"""

    def __init__(self, blob, at, tile):
        b = blob
        if at + 4 > len(b):
            raise Refused(BAD_ANIMATION, 'an animation past the table')
        self.tile = tile
        self.flags, self.delay, n, steps = b[at], b[at + 1], b[at + 2], b[at + 3]
        if self.flags & ~FLAGS:
            raise Refused(BAD_ANIMATION, 'unknown flags 0x%02X' % self.flags)
        if n == 0 or steps == 0:
            raise Refused(BAD_ANIMATION, 'no tiles, entries or steps')
        p = at + 4
        if tile:
            if n > TILES_MAX:
                raise Refused(BAD_ANIMATION, '%d tiles' % n)
            self.places = [word(b, p + 2 * j) for j in range(n)]
            p += 2 * n
            self.all_runs = word(b, p)
            p += 2
            size = 5
        else:
            if n > ENTRIES_MAX:
                raise Refused(BAD_ANIMATION, '%d palette entries' % n)
            r = b[p]
            p += 1
            if not 1 <= r <= n:
                raise Refused(BAD_ANIMATION, '%d runs of %d entries' % (r, n))
            self.runs = [(b[p + 2 * i], b[p + 2 * i + 1]) for i in range(r)]
            p += 2 * r
            if sum(length for _, length in self.runs) != n:
                raise Refused(BAD_ANIMATION, "runs that don't add up to the entries")
            size = 3
        self.count = n
        self.steps = []
        for i in range(steps):
            duration, frame = b[p], word(b, p + 1)
            if duration == 0:
                raise Refused(BAD_ANIMATION, 'a step of 0 ticks')
            self.steps.append((duration, frame, word(b, p + 3)) if tile else (duration, frame))
            p += size
        self.blob = blob

    def frame(self, offset):
        """a frame: its tiles' patterns one after another (K x 32 bytes), or its C colours"""
        size = 32 * self.count if self.tile else self.count
        return bytes(self.blob[offset:offset + size])

    def run_list(self, offset):
        """the runs at an offset: (first, count) pairs"""
        b = self.blob
        return [(b[offset + 1 + 2 * i], b[offset + 2 + 2 * i]) for i in range(b[offset])]


class Table:
    """A table read as GSL_animInit reads it; Refused if it would refuse it"""

    def __init__(self, blob):
        b = bytes(blob)
        if len(b) < 4 or b[0] != VERSION:
            raise Refused(BAD_VERSION, 'not a version 1 animation table')
        t, p = b[1], b[2]
        if t > TILE_ANIMATIONS_MAX or p > PALETTE_ANIMATIONS_MAX:
            raise Refused(BAD_COUNT, '%d tile and %d palette animations' % (t, p))
        self.animations = []
        for i in range(t + p):
            self.animations.append(Animation(b, word(b, 4 + 2 * i), i < t))
        if sum(a.count for a in self.animations if a.tile) > TILES_MAX:
            raise Refused(TOO_MANY_TILES, 'more than %d tiles' % TILES_MAX)
        self.tiles = t
        self.palettes = p
        self.blob = b

    def verify(self):
        """What an editor must get right and GSL_animInit doesn't check: a tile
        animation's places ascending, its runs of all its tiles, and each step's
        runs - the tiles whose pattern differs from the step before's (the first
        step's: from the last's), in runs of tiles side by side in VRAM"""
        for number, a in enumerate(self.animations):
            if not a.tile:
                continue
            assert all(x < y for x, y in zip(a.places, a.places[1:])), '%d: places not ascending' % number
            assert all(p % 32 == 0 for p in a.places), '%d: a place not a tile' % number
            tiles = [p // 32 for p in a.places]
            assert a.run_list(a.all_runs) == runs_of(range(a.count), tiles), '%d: all runs' % number
            for s, (_, frame, runs) in enumerate(a.steps):
                before = a.frame(a.steps[s - 1][1])
                now = a.frame(frame)
                changed = [j for j in range(a.count) if now[32 * j:32 * j + 32] != before[32 * j:32 * j + 32]]
                assert a.run_list(runs) == runs_of(changed, tiles), '%d: step %d runs' % (number, s)


class State:
    """An animation's place in its turn, as GSXAnim keeps it"""

    def __init__(self, animation):
        self.a = animation
        self.restart(animation.flags & BY_GAME)

    def restart(self, wait):
        """tick 0: the first step's frame; waiting for the game, or counting"""
        a = self.a
        self.step = 0
        self.target = a.steps[0][1]
        if wait or len(a.steps) == 1:
            self.state, self.timer = STILL, 0
        elif a.delay:
            self.state, self.timer = DELAY, a.delay
        else:
            self.state, self.timer = RUN, a.steps[0][0]

    def tick(self):
        """one tick on -> whether its frame changed (and so self.step is the step it changed on)"""
        a = self.a
        if self.state == DELAY:
            self.timer -= 1
            if self.timer == 0:
                self.state, self.timer = RUN, a.steps[0][0]
            return False
        if self.state != RUN:
            return False
        self.timer -= 1
        if self.timer:
            return False
        self.step = (self.step + 1) % len(a.steps)
        frame = a.steps[self.step][1]
        self.timer = a.steps[self.step][0]
        if a.flags & ONCE and self.step == len(a.steps) - 1:
            self.state = STILL
        changed = frame != self.target
        self.target = frame
        return changed


class Model:
    """GSXAnim playing a table: VRAM's driven tiles and CRAM's driven entries
    as it leaves them.

    A tile animation's frame change lists its tiles to write: its step's runs
    (the tiles that differ from the step before) - or, if some of its tiles
    still wait from before, all of them, as they may hold anything. It joins
    the queue of the ones waiting at its end, unless it is in it already. The
    VBlank writes the palette animations due, then the queue in order: each
    animation's tiles whole if they and one more (for the animation itself)
    fit in what is left of the budget; the first in line, alone over the
    budget, what fits, one kept for itself; the rest wait."""

    def __init__(self, table, first_tile=0):
        self.t = table
        self.base = first_tile * 32
        self.states = [State(a) for a in table.animations]
        self.pending = [[] for _ in range(table.tiles)]    # per tile animation: its runs waiting, [first, count]
        self.queue = []                                    # the tile animations waiting, the oldest first
        self.palette_due = []
        self.work = dict(events=0, counting=0, fires=0, lists=0, runs=0, palettes=0)
        self.wrote = (0, 0, 0, 0)      # the last VBlank's animations, runs, palette ones and colour runs written
        for number, s in enumerate(self.states):
            a = s.a
            if a.tile:
                if not a.flags & SHOWN:
                    self.list(number, a.all_runs)
            else:
                self.palette_due.append(not a.flags & SHOWN)

    def list(self, i, runs_at):
        a = self.states[i].a
        if self.pending[i]:
            runs_at = a.all_runs
        runs = a.run_list(runs_at)
        self.work['lists'] += 1
        self.work['runs'] += len(runs)
        self.pending[i] = [list(r) for r in runs]
        if self.pending[i] and i not in self.queue:
            self.queue.append(i)

    def changed(self, number, runs_at):
        if number < self.t.tiles:
            self.list(number, runs_at)
        else:
            self.work['palettes'] += 1
            self.palette_due[number - self.t.tiles] = True

    def update(self):
        """a tick on; self.work says what it took, for the costs"""
        counting = [s for s in self.states if s.state != STILL]
        self.work = dict(events=1 if any(s.timer == 1 for s in counting) else 0, counting=len(counting),
                         fires=sum(1 for s in counting if s.timer == 1), lists=0, runs=0, palettes=0)
        for number, s in enumerate(self.states):
            if s.tick():
                self.changed(number, s.a.steps[s.step][2] if s.a.tile else None)

    def launch(self, number):
        s = self.states[number]
        was_last = s.step == len(s.a.steps) - 1
        before = s.target
        s.restart(False)
        if s.target != before:
            a = s.a
            self.changed(number, a.steps[0][2] if a.tile and was_last else (a.all_runs if a.tile else None))

    def waiting(self):
        return sum(c for runs in self.pending for _, c in runs)

    def vblank(self, budget):
        """-> (tile writes [(VRAM byte address, pattern)], colour writes [(CRAM entry, colour)], tiles still waiting)"""
        colours = []
        palettes = colour_runs = 0
        for p in range(self.t.palettes):
            if self.palette_due[p]:
                s = self.states[self.t.tiles + p]
                frame = s.a.frame(s.target)
                palettes += 1
                colour_runs += len(s.a.runs)
                k = 0
                for first, length in s.a.runs:
                    for e in range(length):
                        colours.append((first + e, frame[k]))
                        k += 1
                self.palette_due[p] = False
        tiles = []
        left, wrote = budget, 0
        animations = runs = 0
        while self.queue:
            i = self.queue[0]
            due = sum(c for _, c in self.pending[i])
            if due + 1 <= left:         # its tiles, and one more for itself
                take = due
                left -= due + 1
            elif wrote or left < 2:
                break
            else:                       # the first in line, alone over the budget: what fits
                take = left - 1
                left = 0
            animations += 1
            s = self.states[i]
            frame = s.a.frame(s.target)
            wrote += take
            while take:
                first, count = self.pending[i][0]
                k = min(count, take)
                runs += 1
                for j in range(first, first + k):
                    tiles.append((self.base + s.a.places[j], frame[32 * j:32 * j + 32]))
                if k == count:
                    self.pending[i].pop(0)
                else:
                    self.pending[i][0] = [first + k, count - k]
                take -= k
            if self.pending[i]:
                break               # the first in line, over the budget: the rest waits
            self.queue.pop(0)
        self.wrote = (animations, runs, palettes, colour_runs)
        return tiles, colours, self.waiting()
