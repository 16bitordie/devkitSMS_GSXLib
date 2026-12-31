"""What a jump of the window costs: the cycles from GSL_stripsUpdate's call
of jumpStrips to its return, the line interrupts' handlers left out, for
each jump the camera script makes, table by table of the test ROM.

    python jumpcost.py [table ...]
"""
import sys

import common

tables = [int(a) for a in sys.argv[1:]] or [0, 3, 9, 10]
sp, sms = common.load(camera='_camX')
s = sms.syms
offs = common.module_offsets()
base = common.module_base(sms, offs)
isr = (base, base + offs['_arm'])
isr_lib = (s['_SMS_isr'], s['_SMS_isr'] + 0x100)
jump = base + offs['_jumpStrips']
after = common.return_after_call(sms, s['_GSL_stripsUpdate'], jump, 0x90)

state = {'in': False, 'cycles': 0}
results = {}


def on_step(pc, cycles):
    if state['in'] and not (isr[0] <= pc < isr[1]) and not (isr_lib[0] <= pc < isr_lib[1]):
        state['cycles'] += cycles


order = list(tables)
sel, frames = 0, 418                    # the first one chosen once the ROM is up
order.insert(0, sel)
for kind, what, now in sms.frames(10 ** 9, lambda f: 0, (jump, after), step=1, on_step=on_step):
    if kind == 'int':
        frames += 1
        if frames == 420:
            frames = 0
            order.pop(0)
            if not order:
                break
            sel = order[0]
            common.select(sms, sel)
        continue
    if kind != 'bp':
        continue
    if what == jump:
        state['in'] = True
        state['cycles'] = 0
    elif what == after and state['in']:
        state['in'] = False
        if len(order) <= len(tables):
            results.setdefault(sel, []).append(state['cycles'])

for t in tables:
    r = results.get(t, [])
    print("table %2d %-28s %d jumps, %s cycles" % (t, common.NAMES[t], len(r), sorted(set(r))))
