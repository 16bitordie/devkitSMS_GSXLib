"""Where GSL_stripsUpdate's cycles go: an instruction a slice, cycles by the
function (or assembly label) the PC is in - GSXStrips' statics and labels
from its .sym - over frames 20 to 40 of a table of the test ROM.

    python prof.py [table]
"""
import bisect
import collections
import sys

import common

table = int(sys.argv[1]) if len(sys.argv) > 1 else 0
sp, sms = common.load(camera='_camX')
s = sms.syms
offs = common.module_offsets()
base = common.module_base(sms, offs)
funcs = sorted((base + o, n) for n, o in offs.items())
others = sorted((a, n) for n, a in s.items() if a < 0x8000 and n.startswith('_') and n not in offs
                and n not in ('_Input_update', '_cameraX'))     # common.load's stand-ins
allf = sorted(funcs + others)
addrs = [a for a, _ in allf]


def where(pc):
    i = bisect.bisect_right(addrs, pc) - 1
    return allf[i][1] if i >= 0 else '?'


inside = [False]
acc = collections.Counter()
frames = [0]


def on_step(pc, cycles):
    if inside[0]:
        acc[where(pc)] += cycles


upd = s['_GSL_stripsUpdate']
ret = common.return_after_call(sms, s['_main'], upd)
for kind, what, now in sms.frames(10 ** 9, lambda f: 0, (upd, ret), step=1, on_step=on_step):
    if kind == 'int':
        frames[0] += 1
        if frames[0] == 3 and table:
            common.select(sms, table)
        if frames[0] == 40:
            break
    elif kind == 'bp':
        if what == upd and frames[0] >= 20:
            inside[0] = True
        elif what == ret:
            inside[0] = False
total = sum(acc.values())
print("table %d, frames 20-40: %d cycles in GSL_stripsUpdate calls" % (table, total))
for n, c in acc.most_common(15):
    print("  %-24s %7d  %5.1f%%" % (n, c, 100.0 * c / total))
