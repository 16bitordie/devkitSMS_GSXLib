"""A ROM running GSXStrips, held against the model frame by frame: the lines
the counter runs out on, every count and every scroll value the VBlank and
the interrupts write, and when each value is written (it must show from the
next line: well within the ~224 cycles measured on a Master System 2); the
values the model fills against the ideal worked out on its own from the
table; what GSL_stripsInit answers; and the VDP hazards smsprof sees.

A Checker follows breakpoints on GSL_stripsInit, GSL_stripsUpdate and
GSL_stripsVBlank: the driver runs smsprof's frames() with Checker.bps and
hands each 'bp' to Checker.bp.

It needs no more of smsprof than its Sms, frames() and the two constants of
its clock (ACCEPT_CYCLES, OUT_TAIL), and of GSXStrips than where three of its
labels are - GSL_stripsIdle, which starts its interrupt handlers, and arm and
disarm, which follow them in that order: spans(), from wherever the symbols
come. ONIKIRI's smsprof has a copy of this and of model.py."""
import model

WRITE_MAX = 200     # cycles from acceptance to the end of the OUT: lands on the next line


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
        self.sp, self.sms = sp, sms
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
                                            'first': None, 'answer': None})

    def bp(self, what):
        name = self.bps.get(what)
        if name == 'init':
            self.init()
        elif name == 'update':
            self.update()
        elif name == 'vblank':
            self.vblank()
        elif name == 'pause' and self.frame:
            # the chain stops where it was: the frame isn't one to compare
            self.frame['paused'] = True

    def init(self):
        sms = self.sms
        t = bytes(sms.mem[(sms.m.hl + i) & 0xFFFF] for i in range(200))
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
            elif e[0] == 'accept':
                self.accepts.append(e[1])
            elif e[0] == 'reg' and e[3] in (8, 10):
                pc = e[2]
                if self.arm[0] < pc <= self.arm[1]:
                    f['arm8' if e[3] == 8 else 'arm10'].append(e[4])
                elif self.handlers[0] < pc <= self.handlers[1]:
                    if e[3] == 8:
                        f['h8'].append(e[4])
                        acc = max((a for a in self.accepts if a <= e[1]), default=None)
                        if acc is not None:
                            f['phases'].append(e[1] + sp.ACCEPT_CYCLES + sp.OUT_TAIL - acc)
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
        self.frame = {'n': self.frames, 'sel': self.sel_of(), 'expect': exp, 'paused': False,
                      'model': {'lines': list(getattr(st, 'lines', [])) if exp else [],
                                'start': getattr(st, 'count_start', None),
                                'counts': [c for c in getattr(st, 'counts', []) if c is not None] if exp else []},
                      'lines': [], 'arm8': [], 'arm10': [], 'h8': [], 'h10': [], 'phases': []}

    def close(self, f):
        if f is None or f['paused']:
            return
        r = self.table(f['sel'])
        if f['expect'] is None:
            # the model runs nothing: no strip writes a register (the counter
            # may still run out, the line interrupt off)
            if f['arm8'] or f['arm10'] or f['h8'] or f['h10']:
                r['bad'] += 1
                self.bad += 1
                if r['first'] is None:
                    r['first'] = "frame %d: the strips wrote the scroll, and the model runs nothing" % f['n']
            r['quiet'] = r.get('quiet', 0) + 1
            return
        e, m = f['expect'], f['model']
        got_lines = [ln for ln, _ in f['lines']]
        problems = []
        if got_lines != m['lines']:
            problems.append("ran out on %s, not %s" % (got_lines[:12], m['lines'][:12]))
        if f['arm8'] != [e[0]]:
            problems.append("VBlank scroll %s, not %d" % (f['arm8'], e[0]))
        if f['arm10'] != [m['start']]:
            problems.append("VBlank count %s, not %d" % (f['arm10'], m['start']))
        if f['h8'] != e[1:]:
            k = next((i for i, (a, b) in enumerate(zip(f['h8'], e[1:])) if a != b), min(len(f['h8']), len(e) - 1))
            problems.append("interrupt values differ from interrupt %d (%d written, %d expected): got %s, want %s" % (
                k, len(f['h8']), len(e) - 1, f['h8'][k:k + 6], e[1 + k:7 + k]))
        if f['h10'] != m['counts']:
            problems.append("counts %s, not %s" % (f['h10'][:10], m['counts'][:10]))
        late = [p for p in f['phases'] if p > WRITE_MAX]
        if late:
            problems.append("%d values written late (up to %d cycles in)" % (len(late), max(late)))
        r['frames'] += 1
        r['irqs'] = len(m['lines'])
        if f['phases']:
            r['phase'][0] = min(r['phase'][0], min(f['phases']))
            r['phase'][1] = max(r['phase'][1], max(f['phases']))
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
                print("  %2d %-28s init %d  %3d frames checked, %d off  %3d irqs  written %s cycles in" % (
                    i, nm, ans, r['frames'], r['bad'], r['irqs'], ph))
            else:
                print("  %2d %-28s init %d  %3d frames with nothing to run, %d off" % (
                    i, nm, ans, r.get('quiet', 0), r['bad']))
            if r['first']:
                print("       first: " + r['first'])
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
