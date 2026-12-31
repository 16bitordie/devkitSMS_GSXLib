"""A ROM running GSXStrips, held against the model frame by frame: the lines
the counter runs out on, every count, every scroll value and every colour the
VBlank and the interrupts write, and when - a scroll must show from the next
line, well within the ~224 cycles measured on a Master System 2, and a cut's
colours go in between two lines' pictures, at the cycles
examples/gsxlib_line_colors measured on it, whose model of the VDP (slots.py)
must find them clean -; the values the model fills against the ideal worked
out on its own from the table; what GSL_stripsInit, GSL_stripsMove and
GSL_stripsSetColor answer; and the VDP hazards smsprof sees.

A Checker follows breakpoints on GSL_stripsInit, GSL_stripsUpdate,
GSL_stripsVBlank, GSL_stripsMove and GSL_stripsSetColor: the driver runs
smsprof's frames() with Checker.bps and hands each 'bp' to Checker.bp.

It needs no more of smsprof than its Sms, frames() and the two constants of
its clock (ACCEPT_CYCLES, OUT_TAIL), and of GSXStrips than where three of its
labels are - GSL_stripsIdle, which starts its interrupt handlers, and arm and
disarm, which follow them in that order: spans(), from wherever the symbols
come. ONIKIRI's smsprof has a copy of this and of model.py."""
import os
import sys

import model

WRITE_MAX = 205     # cycles from the interrupt's line to the end of the OUT: lands on the next line
LINE = 228
RUN_AT, RUN_STEP = 203, 16      # a run's colours: cycles into the line, from the interrupt taken
PAIR_AT, PAIR_STEP = 190, 24    # a pair's
RUN_LATE, PAIR_LATE = 4, 23     # the interrupt taken after it comes, at the most: asleep, and not


def clean():
    """the console's word on colours written at these phases, from
    examples/gsxlib_line_colors/check/slots.py - or None, where it isn't"""
    sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'gsxlib_line_colors', 'check'))
    try:
        import slots
    except ImportError:
        return None
    seen = {}

    def ask(phases):
        if phases not in seen:
            # 2 cycles from the V counter's edge, which slots.py counts from,
            # to the interrupt
            seen[phases] = slots.clean([p + 2 for p in phases], 211, 249, **slots.CONSOLE)
        return seen[phases]
    return ask


def spans(idle, arm, disarm):
    """the interrupt handlers' code, and arm's (the VBlank's writes), from
    the addresses of GSL_stripsIdle, arm and disarm"""
    return (idle, arm), (arm, disarm)


class Checker:
    def __init__(self, sp, sms, code, x_of, sel_of=lambda: 0, answer_of=None):
        """code: spans(); x_of() the x of the GSL_stripsUpdate just broken
        on; sel_of() the table running, for the report; answer_of(), when
        there is one, what the ROM keeps of GSL_stripsInit's answer"""
        s = sms.syms
        self.handlers, self.arm = code
        sms.handler = self.handlers
        sms.raster = self.events = []
        self.bps = {s['_GSL_stripsInit']: 'init', s['_GSL_stripsUpdate']: 'update',
                    s['_GSL_stripsVBlank']: 'vblank', s['_GSL_stripsPause']: 'pause'}
        for name, what in (('_GSL_stripsMove', 'move'), ('_GSL_stripsSetColor', 'color')):
            if name in s:
                self.bps[s[name]] = what
        self.sp, self.sms = sp, sms
        # smsprof leaves out the cycles the Z80 takes the interrupt in; the
        # examples' console (common.py) counts them
        self.accept = 0 if getattr(sms, 'accept_counted', False) else sp.ACCEPT_CYCLES
        self.clean = clean()
        self.moves = self.moved = self.colored = 0
        self.asked = []
        self.again = 0                  # frames shown again, the main loop late
        self.x_of, self.sel_of, self.answer_of = x_of, sel_of, answer_of
        self.strips = model.Strips()
        self.frame = None               # this frame's expectations and what came
        self.report = {}
        self.bad = 0
        self.frames = 0
        self.updates = 0
        self.model_answer = None
        self.ideal_bad, self.answer_bad, self.hazards, self.accepts = [], [], [], []

    def table(self, sel):
        return self.report.setdefault(sel, {'frames': 0, 'bad': 0, 'phase': [10 ** 9, 0], 'irqs': 0,
                                            'colors': [10 ** 9, -1], 'first': None, 'answer': None})

    def bp(self, what):
        name = self.bps.get(what)
        if name == 'init':
            self.init()
        elif name == 'update':
            self.update()
        elif name == 'vblank':
            self.vblank()
        elif name == 'move':
            a, m = self.arguments()
            self.moves += 1
            r = self.strips.move(*a)
            self.moved += r == model.OK
            self.asked.append((a, r))
        elif name == 'color':
            a, m = self.arguments()
            self.colored += self.strips.set_color(*a) > 0
        elif name == 'pause' and self.frame:
            # the chain stops where it was: the frame isn't one to compare
            self.frame['paused'] = True

    def arguments(self):
        """three bytes, as SDCC passes them: A, L and the stack"""
        m = self.sms.m
        return (m.a, m.l, self.sms.mem[(m.sp + 2) & 0xFFFF]), m

    def init(self):
        sms = self.sms
        t = bytes(sms.mem[(sms.m.hl + i) & 0xFFFF] for i in range(1024))
        t = t[:model.table_size(t)]
        self.model_answer = self.strips.init(t)
        self.updates = 0
        self.table(self.sel_of())['answer'] = self.model_answer
        if self.frame:
            self.frame['paused'] = True

    def update(self):
        st = self.strips
        x = self.x_of()
        was_filled = st.filled
        st.filled = False
        st.update(x)
        if st.count:
            self.updates += 1
            if st.filled:
                errs = st.ideal_errors(x, self.updates)
                if errs:
                    self.ideal_bad.append((self.sel_of(), errs[:3]))
            else:
                st.filled = was_filled

    def vblank(self):
        # the events since the last VBlank belong to the frame it armed
        f, sp = self.frame, self.sp
        for e in self.events:
            if f is None:
                break
            if e[0] == 'line':
                f['lines'].append((e[2], e[1]))
            elif e[0] == 'cram':
                if self.arm[0] < e[2] <= self.arm[1]:
                    f['armC'].append((e[3], e[4]))
                elif self.handlers[0] < e[2] <= self.handlers[1]:
                    f['hC'].append((e[1], e[3], e[4]))
            elif e[0] == 'accept':
                self.accepts.append(e[1])
            elif e[0] == 'reg' and e[3] in (8, 10):
                pc = e[2]
                if e[3] == 8 and self.arm[0] < pc <= self.arm[1] and f['arm8']:
                    # armed again from the interrupt: the main loop is late, and
                    # the frame on show is shown once more
                    self.close(f)
                    self.again += 1
                    f = self.fresh(f['expect'], f['paused'], e[1])
                if self.arm[0] < pc <= self.arm[1]:
                    f['arm8' if e[3] == 8 else 'arm10'].append(e[4])
                elif self.handlers[0] < pc <= self.handlers[1]:
                    if e[3] == 8:
                        f['h8'].append((e[1], e[4]))
                    else:
                        f['h10'].append(e[4])
            elif e[0] in ('split', 'lost', 'stale'):
                self.hazards.append((self.sel_of(), e[0], hex(e[2])))
        self.events.clear()
        self.accepts.clear()
        self.close(f)
        if self.answer_of and self.model_answer is not None and self.answer_of() != self.model_answer:
            self.answer_bad.append((self.sel_of(), self.answer_of(), self.model_answer))
        self.frames += 1
        st = self.strips
        exp = st.vblank()
        self.frame = self.fresh(exp, False, self.sms._now())

    def fresh(self, expect, paused, now):
        """a frame's expectations, and nothing come yet"""
        return {'n': self.frames, 'sel': self.sel_of(), 'expect': expect, 'paused': paused,
                'at': now % self.sp.FRAME // LINE,
                'lines': [], 'arm8': [], 'arm10': [], 'armC': [], 'h8': [], 'h10': [], 'hC': []}

    def close(self, f):
        if f is None or f['paused']:
            return
        r = self.table(f['sel'])
        if f['expect'] is None:
            # the model runs nothing: no strip writes a register (the counter
            # may still run out, the line interrupt off)
            if f['arm8'] or f['arm10'] or f['h8'] or f['h10'] or f['armC'] or f['hC']:
                r['bad'] += 1
                self.bad += 1
                if r['first'] is None:
                    r['first'] = "frame %d: the strips wrote the scroll, and the model runs nothing" % f['n']
            r['quiet'] = r.get('quiet', 0) + 1
            return
        e, late = f['expect'], self.accept + self.sp.OUT_TAIL
        its = e['its']
        got_lines = [ln for ln, _ in f['lines']]
        problems = []
        if got_lines != [i[0] for i in its]:
            want = [i[0] for i in its]
            k = next((i for i, (a, b) in enumerate(zip(got_lines, want)) if a != b), min(len(got_lines), len(want)))
            problems.append("ran out on %s from interrupt %d on, not %s; armed %d lines into the blank" % (
                got_lines[k:k + 12], k, want[k:k + 12], f['at']))
        if f['arm8'] != [e['scroll']]:
            problems.append("VBlank scroll %s, not %d" % (f['arm8'], e['scroll']))
        if f['arm10'] != [e['count']]:
            problems.append("VBlank count %s, not %d" % (f['arm10'], e['count']))
        top = [(c[0] + i, v) for c in e['colors'] for i, v in enumerate(c[1:])]
        if f['armC'] != top:
            problems.append("VBlank colours %s, not %s" % (f['armC'][:6], top[:6]))
        counts = [i[2] for i in its if i[2] is not None]
        if f['h10'] != counts:
            problems.append("counts %s, not %s" % (f['h10'][:10], counts[:10]))
        scrolls = [(k, j, v) for k, i in enumerate(its) for j, v in enumerate(i[3])]
        got = [v for _, v in f['h8']]
        want = [g if v is None else v for (_, _, v), g in zip(scrolls, got + [None] * len(scrolls))]
        if got != want:
            k = next((i for i, (a, b) in enumerate(zip(got, want)) if a != b), min(len(got), len(want)))
            problems.append("interrupt values differ from value %d (%d written, %d expected): got %s, want %s" % (
                k, len(got), len(want), got[k:k + 6], want[k:k + 6]))
        colors = [(k, j, i, c[0] + i, v) for k, it in enumerate(its) for j, c in enumerate(it[4])
                  for i, v in enumerate(c[1:])]
        if [(n, v) for _, n, v in f['hC']] != [(n, v) for _, _, _, n, v in colors]:
            problems.append("colours of the cuts %s, not %s" % (
                [w[1:] for w in f['hC']][:6], [w[3:] for w in colors][:6]))
        if not problems:
            # when: from the line's start, the moment its interrupt comes
            at = [t for _, t in f['lines']]
            phases = [t + late - at[k] - LINE * j for (t, _), (k, j, _) in zip(f['h8'], scrolls)]
            slow = [p for p in phases if p > WRITE_MAX]
            if slow:
                problems.append("%d values written late (up to %d cycles in)" % (len(slow), max(slow)))
            if phases:
                r['phase'][0] = min(r['phase'][0], min(phases))
                r['phase'][1] = max(r['phase'][1], max(phases))
            rows = {}
            for (t, _, _), (k, j, i, _, _) in zip(f['hC'], colors):
                rows.setdefault((k, j), []).append(t + late - at[k] - LINE * j)
            for (k, _), row in rows.items():
                start, step, most = ((RUN_AT, RUN_STEP, RUN_LATE) if its[k][1] == 'run'
                                     else (PAIR_AT, PAIR_STEP, PAIR_LATE))
                off = [p - start - step * i for i, p in enumerate(row)]
                if min(off) < 0 or max(off) > most or len(set(off)) > 1:
                    problems.append("the colours of a %s %s cycles in" % (its[k][1], row))
                    break
                r['colors'][0] = min(r['colors'][0], off[0])
                r['colors'][1] = max(r['colors'][1], off[0])
                if self.clean and not self.clean(tuple(row)):
                    problems.append("the console would not take colours %s cycles in" % (row,))
                    break
        r['frames'] += 1
        r['irqs'] = len(its)
        if problems:
            r['bad'] += 1
            self.bad += 1
            if r['first'] is None:
                r['first'] = "frame %d: %s" % (f['n'], '; '.join(problems))

    def print_report(self, names):
        """names: each table's, by sel. Returns the problems' count"""
        bad = self.bad
        for i, nm in enumerate(names):
            r = self.report.get(i)
            if r is None:
                print("  %2d %-28s never ran" % (i, nm))
                bad += 1
                continue
            ph = "%d-%d" % tuple(r['phase']) if r['phase'][1] else '-'
            ans = -1 if r['answer'] is None else r['answer']
            if r['frames']:
                print("  %2d %-28s init %d  %3d frames checked, %d off  %3d irqs  written %s cycles in%s" % (
                    i, nm, ans, r['frames'], r['bad'], r['irqs'], ph,
                    ", colours %d-%d late" % tuple(r['colors']) if r['colors'][1] >= 0 else ''))
            else:
                print("  %2d %-28s init %d  %3d frames with nothing to run, %d off" % (
                    i, nm, ans, r.get('quiet', 0), r['bad']))
            if r['first']:
                print("       first: " + r['first'])
        if self.again:
            print("  %d frames shown again, the main loop late" % self.again)
        if self.ideal_bad:
            bad += 1
            print("  against the ideal: %d frames off, first %s" % (len(self.ideal_bad), self.ideal_bad[0]))
        else:
            print("  against the ideal: every value filled within its tolerance")
        if self.answer_bad:
            bad += 1
            print("  GSL_stripsInit answered otherwise than the model: %s" % self.answer_bad[:3])
        if self.hazards:
            bad += 1
            print("  VDP hazards: %d, first %s" % (len(self.hazards), self.hazards[:3]))
        print("  %s" % ("all as modelled" if not bad else "%d frames off" % bad))
        return bad
