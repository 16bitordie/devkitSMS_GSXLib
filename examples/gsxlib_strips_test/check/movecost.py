"""What moving strips costs: the cycles of GSL_stripsMove, table by table of
the test ROM, every strip and every number of them that can move together, a
line down and a line up. The first move of some strips lays more of the
chain out than the ones that follow it: apart. The line interrupts are off
while it runs, so that none counts.

    python movecost.py [table ...]
"""
import sys

import common
import model

TIMES = 4                               # a line down and back, twice
tables = [int(a) for a in sys.argv[1:]] or list(range(common.VALID))
sp, sms = common.load(camera='_camX')
s = sms.syms
sms.raster = events = []
move = s['_GSL_stripsMove']
after = common.return_after_call(sms, s['_main'], move)
results = {}


def moves(st):
    """each strip and number of them, and the lines it is asked to go to"""
    n = len(st.strips)
    for first in range(1, n):
        for count in range(1, n - first + 1):
            line = st.strips[first]['line']
            for k in range(TIMES):
                yield first, count, line + (1 - k % 2), k


order, todo, t0, asked = list(tables), None, None, None
for kind, what, now in sms.frames(10 ** 9, lambda f: 0, (move, after, s['_GSL_stripsInit'])):
    if kind == 'int':
        del events[:]
        if todo is None:                # the ROM is up: the next table, or the first
            if not order:
                break
            common.select(sms, order[0])
            todo = ()
        elif todo and not sms.peek(s['_moveAsked']):
            asked = next(todo, None)
            if asked is None:
                order.pop(0)
                todo = None
                continue
            for name, v in zip(('_moveStrip', '_moveCount', '_moveLine'), asked):
                sms.mem[s[name]] = v & 255
            sms.mem[s['_moveAsked']] = 1
    elif kind == 'bp' and what == s['_GSL_stripsInit']:
        t = bytes(sms.mem[sms.m.hl + i] for i in range(1024))
        st = model.Strips()
        ok = st.init(t[:model.table_size(t)]) == 0 and st.count
        if order and sms.peek(s['_sel']) == order[0]:
            todo = moves(st) if ok else iter(())
    elif kind == 'bp' and what == move:
        t0, line_irq = now, sms.regs[0] & 0x10
        sms.regs[0] &= ~0x10
    elif kind == 'bp' and what == after and asked:
        sms.regs[0] |= line_irq
        made = sms.m.a == 0
        key = 'refused' if not made else 'again' if asked[3] else 'first'
        results.setdefault(order[0], {}).setdefault(key, []).append(now - t0)


def span(v):
    return '%6d-%6d' % (min(v), max(v)) if v else ' ' * 13


print("  %-31s %13s %13s %13s" % ('table', 'the first', 'again', 'refused'))
for k in tables:
    r = results.get(k, {})
    print("  %2d %-28s %s %s %s" % (k, common.NAMES[k], *(span(r.get(n)) for n in ('first', 'again', 'refused'))))
