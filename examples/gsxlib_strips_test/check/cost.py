"""What GSXStrips costs a frame, table by table, on the test ROM: the cycles
of the main loop's GSL_stripsUpdate (entry to return; the calls an interrupt
broke into are counted apart) with the window moving and still - the most
of the moving ones is a jump's - and the line interrupts' (from the chain:
116 cycles each, 230 where one sets a count, 35 more the frame's first and
5 the last, the 13 of each acceptance included - as measured in ONIKIRI).

    python cost.py [frames per table]
"""
import os
import sys

import common
import model

frames_each = int(sys.argv[1]) if len(sys.argv) > 1 else 400
sp, sms = common.load(camera='_camX')
s = sms.syms
sms.raster = events = []
upd = s['_GSL_stripsUpdate']
ret = common.return_after_call(sms, s['_main'], upd)
st = model.Strips()
per, irqcost = {}, {}
sel, frames, entry, prevx = 0, 0, None, None
for kind, what, now in sms.frames(10 ** 9, lambda f: 0, (upd, ret, s['_GSL_stripsInit'])):
    if kind == 'int':
        frames += 1
        if frames == frames_each:
            frames = 0
            sel += 1
            if sel == common.VALID:
                break
            common.select(sms, sel)
        continue
    if kind != 'bp':
        continue
    if what == s['_GSL_stripsInit']:
        t = bytes(sms.mem[sms.m.hl + i] for i in range(200))
        if st.init(t[:model.table_size(t)]) == 0 and st.irqs:
            slow = sum(1 for c in st.counts if c is not None)
            irqcost[sms.peek(s['_sel'])] = (st.irqs - slow) * 116 + slow * 230 + 35 + 5
    elif what == upd:
        entry = (now, len(events), sms.peek(s['_camX'], 'w'))
    elif what == ret and entry:
        t0, i0, x = entry
        broke = sum(1 for e in events[i0:] if e[0] == 'accept')
        r = per.setdefault(sel, {'moving': [], 'still': [], 'broken': 0})
        if broke:
            r['broken'] += 1
        else:
            r['moving' if prevx is not None and x != prevx else 'still'].append(now - t0)
        prevx = x
        entry = None
        del events[:]

print(os.path.basename(common.ROM))
print("  %-28s %13s %13s %9s %15s" % ('table', 'update moving', 'update still', 'interrupts', 'frame, moving'))
for i, nm in enumerate(common.NAMES[:common.VALID]):
    r = per.get(i)
    if not r:
        continue
    mv = sorted(r['moving'])
    sl = sorted(r['still'])
    ic = irqcost.get(i, 0)
    worst = (mv[-1] if mv else 0) + ic
    print("  %-28s %6d-%6d %6d-%6d %9d %8d (%4.1f%%) %s" % (
        nm, mv[0] if mv else 0, mv[-1] if mv else 0, sl[0] if sl else 0, sl[-1] if sl else 0, ic,
        worst, 100.0 * worst / sp.FRAME, "(%d calls interrupted)" % r['broken'] if r['broken'] else ''))
