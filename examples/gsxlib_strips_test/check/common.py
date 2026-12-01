"""What the checking scripts share: ONIKIRI's smsprof, the test ROM, and
GSXStrips' symbols.

smsprof is ONIKIRI's tools/profile/smsprof.py, a headless Master System
(it needs the z80 package: pip install z80): set SMSPROF to the folder it
is in."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FORK = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
ROM = os.path.join(FORK, 'examples', 'gsxlib_strips_test', 'gsxlib_strips_test.sms')
SYM = os.path.join(FORK, 'GSXLib', 'src', 'GSXStrips.sym')

# the test ROM's tables, in its order: the first VALID ones run
NAMES = ['v1', 'v1 modes', 'slices', 'gradient, camera', 'gradient, own (2 lines)',
         'gradient + wave, over stage', 'wave', 'top gradient (2 lines)', 'strip on line 1',
         'all at once', 'the most',
         'lake: gradient + tapered', 'tapered, up (2 lines)', 'two tapered, fast', 'tapered after a wave',
         'tapered before a wave', 'tapered, the whole room', 'tapered, tall and still', 'tapered, one value',
         'too many interrupts', 'too many waves', 'too many gradients', 'lines not ascending',
         'not from line 0', 'v1 row 24', 'line 192', 'mode 3', 'unknown flag', 'v1 with a v2 flag',
         'no strips', 'v1 nine', 'v2 seventeen', 'wave: no amplitude', 'wave: 32 px',
         'wave: 1 line long', 'tapered, and no wave', 'tapered: no amplitude', 'tapered: 32 px',
         'three waves, two tapered', 'tapered: a byte over', 'tapered: over beside a wave', 'tapered: 128 values',
         'playfield alone']
VALID = 19


def smsprof():
    """ONIKIRI's smsprof, from the folder SMSPROF names"""
    where = os.environ.get('SMSPROF')
    if not where or not os.path.isfile(os.path.join(where, 'smsprof.py')):
        sys.exit("set SMSPROF to the folder of ONIKIRI's smsprof.py (its tools/profile)")
    if where not in sys.path:
        sys.path.insert(0, where)
    import smsprof as sp
    return sp


def load(rom=ROM, start='_GSL_stripsUpdate', camera=None):
    """A ROM on smsprof's Master System. smsprof counts game frames from the
    main loop's first call of ONIKIRI's Input_update, and logs the camera's x
    with each scroll register write: start (the frame's GSL_stripsUpdate,
    by default) and camera (a word in RAM, or none) stand in for them."""
    sp = smsprof()
    sms = sp.Sms(rom)
    s = sms.syms
    s['_Input_update'] = s[start]
    s['_cameraX'] = s[camera] if camera else 0xC000
    return sp, sms


def module_offsets(sym=SYM):
    """GSXStrips' symbols, its statics and assembly labels too, as offsets
    into its module (its .sym)"""
    out = {}
    for line in open(sym):
        p = line.split()
        if len(p) >= 4 and p[0] == '0' and p[3] in ('R', 'GR'):
            out[p[1]] = int(p[2], 16)
    return out


def module_base(sms, offs):
    """Where GSXStrips' module starts in a ROM"""
    return sms.syms['_GSL_stripsIdle'] - offs['_GSL_stripsIdle']


def code_spans(sms, offs=None):
    """lockstep.spans() for a ROM, from GSXStrips' .sym"""
    import lockstep
    offs = offs or module_offsets()
    base = module_base(sms, offs)
    return lockstep.spans(base + offs['_GSL_stripsIdle'], base + offs['_arm'], base + offs['_disarm'])


def return_after_call(sms, caller, callee, span=0x400):
    """The instruction after caller's first CALL to callee (an address)"""
    lo, hi = callee & 0xFF, callee >> 8
    for a in range(caller, caller + span):
        if sms.rom_byte(a) == 0xCD and sms.rom_byte(a + 1) == lo and sms.rom_byte(a + 2) == hi:
            return a + 3
    raise SystemExit("no call to 0x%04X after 0x%04X" % (callee, caller))


def select(sms, sel):
    """The test ROM on to table sel, from its next frame"""
    sms.mem[sms.syms['_sel']] = sel
    sms.mem[sms.syms['_poked']] = 1
