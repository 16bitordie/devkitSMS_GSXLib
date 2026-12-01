/* **************************************************
   GSXLib strips - raster parallax over a GSXLib map
   (see GSXStrips.h and PARALLAX.md)

   How it works. The scroll changes on some lines: a
   strip's first, and each value of a strip that takes
   one a line (or every 2). A scroll written from a line
   interrupt shows from the next line if it is written
   within ~224 cycles of the interrupt (measured on a
   Master System 2 and in Emulicious with
   examples/gsxlib_line_timing): for each of those lines
   the counter runs out the line before, and the
   interrupt writes the value 63 cycles in. The counter
   (VDP register 10) reloads, when it runs out, with what
   the register holds then, so each interrupt can only set
   the count after next: the VBlank's count runs out twice
   to set the chain up - on R and 2R + 1: dummies, which
   write the scroll already showing, where no line needs
   one - and an interrupt sets the count only where it
   changes: within a run of lines it doesn't, and those
   interrupts are the short ones. The last sets 255,
   which never runs out in a frame.

   The interrupts dispatch through the shadow registers
   (crt0_strips.s: ex af,af' / exx / jp (hl)): HL' the
   next one's handler, DE' its value, B' the interrupts
   left to the next that sets a count, C' the VDP's port.
   Nothing else may use them while interrupts are on.

   Each strip's top line position, in 8.8 px, is the
   window's x times its factor plus its drift, added up
   frame after frame; its scroll is minus its high byte.
   Rows repeat every 256 px (PARALLAX.md section 3), so 16
   bits keep all there is of it. A gradient also keeps its
   spread - its last line's position less its top line's -
   mod 65536 x (its values - 1), as the quotient and the
   remainder of that division, from which the values in
   between follow by sums, and the spread mod 65536 for
   its last line's, exact. To take no product while the
   window moves, the steps for each move of -8..+8 px are
   worked out once, at init, by sums. GSL_stripsUpdate
   works a frame's values out into a table of their own,
   by a program init builds, and the VBlank hands it to
   the interrupt: one table is on the screen while the
   next frame's is filled.

   A wave's px are looked up by its phase. A tapered one
   - a height a line - would take a product a line: init
   works out instead, for 128 steps of a turn, in the
   order its crests take them, which values move a px from
   each to the next, a byte each: half a turn of them, the
   other half being the same negated. A frame walks from
   the step it is at to its phase's, and takes the px off
   its values: at a calm pace, a couple of bytes.

   All of it is assembly, init and the jumps too: in C
   they took twice the room of all of this, and SDCC's
   32-bit arithmetic besides. examples/gsxlib_strips_test
   is the ROM it is checked with.
   ************************************************** */

#include "SMSlib.h"
#include "GSXStrips.h"

#define SCREEN_LINES    192
#define SCREEN_ROWS     24
#define V1_STRIPS_MAX   8
#define STEP_MOST       8       /* px the window moves a frame at the most */
#define STEPS           (2 * STEP_MOST + 1)
#define GRADIENTS_MAX   8
#define WAVES           GSL_STRIPS_WAVES_MAX
#define IRQS_ROOM       (GSL_STRIPS_IRQS_MAX + 2)   /* and the chain's dummies */
#define WAVE_MAX_PX     31
#define PER_LINE        (GSL_STRIP_GRADIENT | GSL_STRIP_WAVE)
#define GSTATE          6       /* a gradient's state: span, rem, quot, low */
#define GSTEP           5       /* a gradient's step: rem, quot, low */
#define TAPER_MAX       GSL_STRIPS_TAPER_MAX
#define TAPER_HEAD      5       /* a tapered wave's room, before its px */
#define TURN            128     /* the steps of a turn its px go by */
#define PROGRAM_ROOM    (3 * GSL_STRIPS_MAX + 3 * GRADIENTS_MAX + 5 * WAVES + 1)

/* the fill program's operations (fillTable) */
#define OP_END          0
#define OP_UNIFORM      1       /* at: one value */
#define OP_GRADIENT     2       /* at, state, values - 1: the values, the last exact */
#define OP_WAVE_ON      3       /* at, wave, values: the strip's value, less the wave */
#define OP_WAVE_OVER    4       /* wave, values: the last values, less the wave */
#define OP_TAPER_ON     5       /* at, wave, values, room: as OP_WAVE_ON, tapered */
#define OP_TAPER_OVER   6       /* wave, values, room: as OP_WAVE_OVER */

static unsigned char stripCount;            /* strips running: 0, nothing to run */
static unsigned char moving;                /* something moves every frame */
static unsigned char stale;                 /* tables behind the strips' latest */
static unsigned int stripsX;                /* the x the strips are at */

/* each strip's top line's position, and its steps for each move: [move +
   STEP_MOST][strip], the drift in each (the row of no move is the drift; the
   next, the factor more) */
static unsigned int at[GSL_STRIPS_MAX];
static unsigned int pSteps[STEPS][GSL_STRIPS_MAX];

/* a gradient's state - its span (values - 1), its spread as rem + quot x
   span, and mod 65536 (low) - and its steps for each move, the same way:
   [move + STEP_MOST][gradient] */
static unsigned char gradients;
static unsigned char gState[GRADIENTS_MAX][GSTATE];
static unsigned char gSteps[STEPS][GRADIENTS_MAX][GSTEP];

/* a wave's phase (the strip's top value's: 65536 a wave), its steps a frame
   and a value on, and, in waveRam, its px for each phase, 256 of them, read
   at (wPage:phase high byte + <waveRam), so they need no alignment: plain
   waves' from its end back. A tapered one's phase and steps a frame go the
   way its crests do, the shorter round the turn, and its room, from its start
   on, is: the step of the turn its px are at; where the changes to the next
   step are, and the first step's; its px, a byte a value, for that step; and
   the changes to each step of half a turn from the one before - a value that
   moves a px, from 1, + 0x80 if down - and a 0 */
static unsigned char waves;
static unsigned int wPhase[WAVES];
static unsigned int wPerFrame[WAVES];
static unsigned int wPerSample[WAVES];
static unsigned char wPage[WAVES];
static unsigned char waveRam[256 * WAVES];

static unsigned char program[PROGRAM_ROOM];
static unsigned char *fillOut;

/* The chain: irqs interrupts a frame - the VBlank's dummies with them - each
   writing its value of the table being shown (values[t][1 + i]; [0] is the
   VBlank's). segTable: the interrupts to the first that sets a count, then
   for each that does, the count and the interrupts to the next (0 after the
   last). Init lists the lines the interrupts come on in values[0] */
static unsigned char irqs;
static unsigned char leading;               /* dummies before the first change */
static unsigned char middle;                /* a dummy second, after the first */
static unsigned char countStart;            /* the count the VBlank starts */
static unsigned char segTable[1 + 2 * IRQS_ROOM];
static unsigned char *segNext;              /* the interrupt's place in it */
static unsigned char values[2][1 + IRQS_ROOM];
static unsigned char *filling;
static unsigned char *showing;
static unsigned char filled;                /* filling has the next frame in it */
static unsigned char armed;                 /* the line interrupt is on */

/* a jump's arithmetic, and init's */
static unsigned char gA[GSTEP], gB[GSTEP];
static unsigned int jMoved, jN;
static unsigned char jSign;                 /* nonzero: a jump left */
static unsigned char iV1;                   /* nonzero: a version 1 table */
static unsigned char iCount;                /* its strips */
static const unsigned char *iFirst;         /* its first */
static unsigned char iStrip, iFlags, iLine, iEnd, iSamples;
static unsigned int iSpeed;
static const unsigned char *iExtra;         /* the strip's end speed, or wave */
static const unsigned char *iWaveAt;
static const unsigned char *iNext;
static unsigned char *iIrqAt;               /* where its first interrupt's line goes */
static unsigned char *iProgram;
static unsigned char iPlain;                /* the table's plain waves */
static unsigned char iPage;                 /* the next one's page of waveRam */
static unsigned char *iRoom;                /* the next tapered one's room */
static unsigned char *iRoomEnd;             /* where the plain ones' px start */
static unsigned int tPer;                   /* a tapered wave's phase a value on */
static unsigned int tTop, tBottom, tStep;   /* its heights, and a value's step */
static unsigned int tHeight, tPhase;        /* a value's, as they are worked out */
static unsigned char *tPx;                  /* its px */
static unsigned char *tNext;                /* past its room */
static unsigned char tPass, tValue;         /* the pass, the value */
static unsigned char tBack;                 /* 63: the steps of a half the other way */

/* ---- the interrupt ------------------------------------------------------ */

/* The handlers come in with the shadow registers in - HL' themselves, DE'
   the next value, B' the interrupts to the next one that sets a count, C'
   the VDP's control port - 25 cycles after the Z80 starts taking the
   interrupt. GSL_stripsIdle is anything with no strip's line due: SMS_isr,
   with the registers the interrupt found. The frame's first checks it is not
   the VBlank's (a frame armed too late leaves the dispatch on it), then is
   as the rest: the value written 63 cycles in (98 the first), the interrupt
   taken off, and, where it sets one, the count after next. 116 cycles, 230
   with a count (235 the last), the first 35 more */
void GSL_stripsIdle (void) __naked
{
  __asm
    exx
    ex af, af'                          ; '
    jp _SMS_isr

_gs_hFirst::
    in a, (0x7E)                        ; the V counter: no flag touched
    cp a, #0xC0
    jr nc, _GSL_stripsIdle              ; the VBlank interrupt
    ld hl, #_gs_hRun                    ; then the rest of the chain
_gs_hRun::
    ld a, (de)                          ; 7
    out (c), a                          ; 12
    ld a, #0x88                         ; 7  register 8, the horizontal scroll
    out (c), a                          ; 12 63 in: shows from the next line
    in a, (c)                           ; 12 the interrupt taken off
    inc de                              ; 6
    djnz 1$                             ; 13
    ld hl, (_segNext)                   ; this one sets a count
    ld a, (hl)
    out (c), a
    ld a, #0x8A                         ; register 10, the line counter
    out (c), a
    inc hl
    ld b, (hl)                          ; the interrupts to the next that does
    inc hl
    ld (_segNext), hl
    ld hl, #_gs_hRun
    inc b
    dec b
    jr nz, 1$
    ld hl, #_GSL_stripsIdle             ; the end of the chain
1$: exx                                 ; 4
    ex af, af'                          ; 4 '
    ei                                  ; 4
    ret                                 ; 10: 116 cycles
  __endasm;
}

/* the frame's chain armed: the top strip's scroll, the VBlank's count, the
   dispatch on its first interrupt. v: the table to show */
static void arm (const unsigned char *v) __naked
{
  (void)v;                              /* in HL */
  __asm
    di
    ld a, (hl)                          ; the scroll of the top strip
    out (0xBF), a
    ld a, #0x88
    out (0xBF), a
    ld a, (_countStart)
    out (0xBF), a
    ld a, #0x8A
    out (0xBF), a
    inc hl
    push hl                             ; the value of the first interrupt
    ld a, (_segTable)
    exx
    pop de
    ld b, a
    ld c, #0xBF
    ld hl, #_gs_hFirst
    exx
    ei
    ret
  __endasm;
}

/* the dispatch back on SMS_isr, wherever the chain was */
static void disarm (void) __naked
{
  __asm
    di
    exx
    ld hl, #_GSL_stripsIdle
    ld c, #0xBF
    exx
    ei
    ret
  __endasm;
}

/* ---- a frame's work ------------------------------------------------------- */

/* each strip on by a step: k is the move + STEP_MOST, its row of steps one
   for each strip (79 cycles a strip) */
static void stepStrips (unsigned char k) __naked
{
  (void)k;                              /* in A */
  __asm
    ld l, a                             ; the row of the move: 32 bytes a row
    ld h, #0
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    ld de, #_pSteps
    add hl, de
    ex de, hl
    ld hl, #_at
    ld a, (_stripCount)
    ld b, a
1$: ld a, (de)                          ; the position plus the step
    add a, (hl)
    ld (hl), a
    inc de
    inc hl
    ld a, (de)
    adc a, (hl)
    ld (hl), a
    inc de
    inc hl
    djnz 1$
    ret
  __endasm;
}

/* the gradients' spreads and the waves' phases on by a step: k is the move
   + STEP_MOST (~95 cycles a gradient, 50 a wave). gs_stepWaves: the waves
   alone */
static void stepRest (unsigned char k) __naked
{
  (void)k;                              /* in A */
  __asm
    ld c, a
    ld a, (_gradients)
    or a, a
    jr z, gs_stepWaves
    ld b, a
    ld l, c                             ; the row of the move: 8 steps of 5
    ld h, #0
    add hl, hl
    add hl, hl
    add hl, hl
    ld e, l
    ld d, h
    add hl, hl
    add hl, hl
    add hl, de
    ld de, #_gSteps
    add hl, de
    ex de, hl
    ld hl, #_gState
1$: ld c, (hl)                          ; the span
    inc hl
    ld a, (de)                          ; the remainder plus its step
    add a, (hl)
    jr c, 2$                            ; past 255: past the span
    cp a, c
    ccf
    jr nc, 3$
2$: sub a, c                            ; the span off it: one more to the
    scf                                 ; quotient
3$: ld (hl), a
    inc hl
    inc de
    ld a, (de)                          ; the quotient plus its step
    adc a, (hl)
    ld (hl), a
    inc hl
    inc de
    ld a, (de)
    adc a, (hl)
    ld (hl), a
    inc hl
    inc de
    ld a, (de)                          ; the spread mod 65536 plus its step
    add a, (hl)
    ld (hl), a
    inc hl
    inc de
    ld a, (de)
    adc a, (hl)
    ld (hl), a
    inc hl
    inc de
    djnz 1$
gs_stepWaves:
    ld a, (_waves)                      ; the waves: a frame on
    or a, a
    ret z
    ld b, a
    ld hl, #_wPhase
    ld de, #_wPerFrame
1$: ld a, (de)
    add a, (hl)
    ld (hl), a
    inc de
    inc hl
    ld a, (de)
    adc a, (hl)
    ld (hl), a
    inc de
    inc hl
    djnz 1$
    ret
  __endasm;
}

/* The strips' values into the table being filled, from fillOut on, by the
   program init built: an operation a strip, two for a gradient with a wave.
   A uniform strip, ~95 cycles; a gradient, ~560 and 61 a value; a wave, 83
   a value; a tapered one, 46 a value, and ~66 a step of its turn and ~98 a
   px a value moves on the way to its phase */
static void fillTable (void) __naked
{
  __asm
    push ix
    push iy
    ld hl, #_program
    ld de, (_fillOut)
10$: ld a, (hl)
    inc hl
    dec a
    jr nz, 12$
    ld c, (hl)                          ; OP_UNIFORM: its position high byte,
    inc hl                              ; negated
    ld b, (hl)
    inc hl
    ld a, (bc)
    neg
    ld (de), a
    inc de
    jr 10$
12$: jp m, 14$                          ; OP_END
    push hl
    pop iy                              ; IY: the operation, past its code
    dec a
    jr z, 20$                           ; OP_GRADIENT
    dec a
    jp z, 40$                           ; OP_WAVE_ON
    dec a
    jp z, 50$                           ; OP_WAVE_OVER
    dec a
    jp z, 60$                           ; OP_TAPER_ON
    jp 63$                              ; OP_TAPER_OVER
14$: pop iy
    pop ix
    ret

20$: ld l, 0 (iy)                       ; a gradient: its position, its state,
    ld h, 1 (iy)                        ; the values but the last
    ld c, (hl)
    inc hl
    ld b, (hl)                          ; its top line position
    push bc                             ; for its last line
    push de                             ; where its values go
    ld a, #255                          ; 255 less the position: a value is
    sub a, c                            ; its high byte, minus that of the
    ld e, a                             ; position, and the sums subtract
    ld a, b
    neg
    ld d, a
    push de
    ld l, 2 (iy)                        ; its state
    ld h, 3 (iy)
    ld c, (hl)                          ; the span
    inc hl
    ld a, (hl)                          ; the remainder
    inc hl
    ld e, (hl)
    inc hl
    ld d, (hl)                          ; the quotient
    push de
    ld h, a                             ; the remainder times 256 over the
    ld l, #0                            ; span: the fraction a value steps on,
    ld b, #8                            ; beyond the quotient
21$: add hl, hl
    jr c, 22$
    ld a, h
    cp a, c
    jr c, 23$
22$: ld a, h
    sub a, c
    ld h, a
    inc l
23$: djnz 21$
    ld c, l                             ; the fraction
    pop de                              ; the quotient
    ld b, 4 (iy)                        ; the values but the last
    pop hl                              ; 255 less the position
    pop ix                              ; where the values go
    xor a, a                            ; the sum of the fractions
24$: ld 0 (ix), h                       ; 19 the value
    inc ix                              ; 10
    add a, c                            ; 4  the fraction: a carry, one more
    sbc hl, de                          ; 15
    djnz 24$                            ; 13
    ld l, 2 (iy)                        ; the last line: the position plus the
    ld h, 3 (iy)                        ; spread mod 65536
    ld bc, #4
    add hl, bc
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a
    pop bc
    add hl, bc
    ld a, h
    neg
    ld 0 (ix), a
    inc ix
    push ix
    pop de
    ld bc, #5
    add iy, bc
    push iy
    pop hl
    jp 10$

40$: ld l, 0 (iy)                       ; a wave on the strip: its position
    ld h, 1 (iy)                        ; high byte, w, count
    ld a, (hl)
    neg                                 ; the value of the strip
    ld c, 2 (iy)
    ld b, 3 (iy)
    push iy
    .db 0xFD, 0x6F                      ; ld iyl, a
    call 70$
41$: ld a, h                            ;                 4  the phase: its px
    .db 0xDD, 0x6F                      ; ld ixl, a       8
    .db 0xFD, 0x7D                      ; ld a, iyl       8  the value of the strip
    sub a, <_waveRam (ix)               ;                 19
    ld (de), a                          ;                 7
    inc de                              ;                 6
    add hl, bc                          ;                 11
    .db 0xFD, 0x25                      ; dec iyh         8
    jr nz, 41$                          ;                 12: 83
    pop iy
    ld bc, #4
    add iy, bc
    push iy
    pop hl
    jp 10$

50$: ld a, e                            ; a wave over the last values: w,
    sub a, 1 (iy)                       ; count. Back to the first of them
    ld e, a
    jr nc, 51$
    dec d
51$: ld c, 0 (iy)
    ld b, 1 (iy)
    push iy
    call 70$
52$: ld a, h                            ;                 4  the phase: its px
    .db 0xDD, 0x6F                      ; ld ixl, a       8
    ld a, (de)                          ;                 7  the value there
    sub a, <_waveRam (ix)               ;                 19
    ld (de), a                          ;                 7
    inc de                              ;                 6
    add hl, bc                          ;                 11
    .db 0xFD, 0x25                      ; dec iyh         8
    jr nz, 52$                          ;                 12: 82
    pop iy
    ld bc, #2
    add iy, bc
    push iy
    pop hl
    jp 10$

60$: ld l, 0 (iy)                       ; a tapered wave on the strip: its
    ld h, 1 (iy)                        ; position high byte; wave, values, room
    ld a, (hl)
    neg                                 ; the value of the strip
    push af
    inc iy
    inc iy
    call 80$
    pop af
    ld c, a
61$: ld a, c                            ;                 4
    sub a, (hl)                         ;                 7  less its px
    ld (de), a                          ;                 7
    inc hl                              ;                 6
    inc de                              ;                 6
    djnz 61$                            ;                 13: 43
62$: ld bc, #4
    add iy, bc
    push iy
    pop hl
    jp 10$

63$: ld a, e                            ; a tapered wave over the last values:
    sub a, 1 (iy)                       ; wave, values, room. Back to the first
    ld e, a
    jr nc, 64$
    dec d
64$: call 80$
65$: ld a, (de)                         ;                 7
    sub a, (hl)                         ;                 7  less its px
    ld (de), a                          ;                 7
    inc hl                              ;                 6
    inc de                              ;                 6
    djnz 65$                            ;                 13: 46
    jr 62$

    ; a tapered wave on to its phase: IY its wave, values and room. HL: its
    ; px, B: its values, DE and IY kept. From the step of the turn the px are
    ; at on to the nearest one to the phase: IYH the steps to go, IXL those
    ; left of this half of the turn, IYL the sign its changes take (the second
    ; half is the first, negated), BC the px less 1, which changes count from
80$: push de
    ld c, 0 (iy)
    ld b, #0
    ld hl, #_wPhase + 1
    add hl, bc
    add hl, bc
    ld a, (hl)
    inc a
    srl a                               ; the step nearest the phase
    ld l, 2 (iy)
    ld h, 3 (iy)
    ld e, (hl)                          ; the one its px are at
    ld (hl), a
    sub a, e
    and a, #(TURN - 1)
    jr z, 89$                           ; the same
    push iy
    push hl
    .db 0xFD, 0x67                      ; ld iyh, a
    ld a, e
    and a, #(TURN / 2)
    add a, a
    .db 0xFD, 0x6F                      ; ld iyl, a
    ld a, e
    cpl
    and a, #(TURN / 2 - 1)
    inc a
    .db 0xDD, 0x6F                      ; ld ixl, a
    inc hl
    ld e, (hl)
    inc hl
    ld d, (hl)                          ; the changes to the step after it
    ld bc, #(TAPER_HEAD - 3)
    add hl, bc
    ld c, l
    ld b, h
    ex de, hl
81$: ld a, (hl)                         ;                 7  a value that moves
    inc hl                              ;                 6
    or a, a                             ;                 4
    jr z, 83$                           ;                 7
    .db 0xFD, 0xAD                      ; xor a, iyl      8
    jp m, 82$                           ;                 10
    add a, c                            ;                 4
    ld e, a                             ;                 4
    ld a, b                             ;                 4
    adc a, #0                           ;                 7
    ld d, a                             ;                 4
    ld a, (de)                          ;                 7
    inc a                               ;                 4
    ld (de), a                          ;                 7
    jr 81$                              ;                 12: 95
82$: and a, #0x7F
    add a, c
    ld e, a
    ld a, b
    adc a, #0
    ld d, a
    ld a, (de)
    dec a
    ld (de), a
    jr 81$
83$: .db 0xDD, 0x2D                     ; dec ixl         the next step
    jr z, 85$
84$: .db 0xFD, 0x25                     ; dec iyh
    jr nz, 81$
    ex de, hl
    pop hl
    pop iy
    push hl
    inc hl
    ld (hl), e
    inc hl
    ld (hl), d
    pop hl
89$: ld bc, #TAPER_HEAD
    add hl, bc
    ld b, 1 (iy)
    pop de
    ret
85$: pop hl                             ; the half done: the first step again,
    push hl                             ; negated
    inc hl
    inc hl
    inc hl
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a
    .db 0xFD, 0x7D                      ; ld a, iyl
    xor a, #0x80
    .db 0xFD, 0x6F                      ; ld iyl, a
    .db 0xDD, 0x2E, TURN / 2            ; ld ixl, #TURN / 2
    jr 84$

    ; wave C over B values: IYH the count, IXH the page of its px (with the
    ; displacement <waveRam, wherever waveRam is), HL its phase, BC its step
    ; a value (the undocumented halves of IX and IY, written as bytes:
    ; sdasz80 does not know them)
70$:
    .db 0xFD, 0x60                      ; ld iyh, b
    ld b, #0
    ld hl, #_wPage
    add hl, bc
    ld a, (hl)
    .db 0xDD, 0x67                      ; ld ixh, a
    ld hl, #_wPerSample
    add hl, bc
    add hl, bc
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a
    push hl
    ld hl, #_wPhase
    add hl, bc
    add hl, bc
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a
    pop bc
    ret
  __endasm;
}

/* The strips on by a jump of the window (HL: the move, mod 65536): each
   strip by the move times its factor (its step for a px less its step for
   none) plus its drift (its step for none); each gradient by the move times
   its step of a px, doubling from the move's top bit, plus its drift's; the
   waves a frame on. The move is the whole way from the x before to the x
   now, both taken as 0..65535 (the borrow of x - move: which way), so the
   strips at an x are the same however the window got there. A few thousand
   cycles a gradient */
static void jumpStrips (int moved) __naked
{
  (void)moved;                          /* in HL */
  __asm
    ld (_jMoved), hl
    ex de, hl
    ld hl, (_stripsX)                   ; the x now less the move: a borrow,
    or a, a                             ; the x before was past it - a move
    sbc hl, de                          ; left
    sbc a, a
    ld (_jSign), a
    ld a, (_stripCount)
    ld b, a
    ld hl, #_at
1$: push bc
    push hl
    ld bc, #(_pSteps - _at + 2 * GSL_STRIPS_MAX * STEP_MOST)
    add hl, bc                          ; its step for no move: the drift
    ld e, (hl)
    inc hl
    ld d, (hl)
    ld bc, #(2 * GSL_STRIPS_MAX - 1)
    add hl, bc
    ld a, (hl)                          ; for a px: the factor more
    inc hl
    ld h, (hl)
    ld l, a
    push de
    or a, a
    sbc hl, de
    ex de, hl
    ld hl, (_jMoved)
    call gs_mul16                       ; the move times the factor
    pop de
    add hl, de                          ; and the drift
    ex de, hl
    pop hl
    ld a, (hl)
    add a, e
    ld (hl), a
    inc hl
    ld a, (hl)
    adc a, d
    ld (hl), a
    inc hl
    pop bc
    djnz 1$

    ld a, (_gradients)
    or a, a
    jp z, gs_stepWaves
    ld b, a
    ld hl, (_jMoved)
    ld a, (_jSign)
    or a, a
    call nz, gs_negHL
    ld (_jN), hl                        ; the size of the move
    ld hl, #_gState
    ld de, #_gSteps + GSTEP * GRADIENTS_MAX * STEP_MOST
2$: push bc
    push hl
    push de
    ld c, (hl)                          ; C: the span
    ex de, hl
    ld de, #_gB
    call gs_copy5                       ; its step for no move: of the drift
    ld de, #(GSTEP * GRADIENTS_MAX - GSTEP)
    add hl, de
    ld de, #_gA
    call gs_copy5                       ; for a px: that of a px more
    ld hl, #_gB
    call gs_neg
    ld hl, #_gA
    ld de, #_gB
    call gs_add                         ; gA: the step of a px
    ld hl, #_gB
    ld b, #GSTEP
3$: ld (hl), #0
    inc hl
    djnz 3$
    ld hl, (_jN)
    ld b, #16
4$: add hl, hl                          ; past the leading zeros of the size
    jr c, 6$                            ; its top bit: the step of a px
    djnz 4$
    jr 8$
5$: push hl                             ; then each bit: twice what it was,
    ld hl, #_gB                         ; and that of a px more if it is set
    ld d, h
    ld e, l
    call gs_add
    pop hl
    add hl, hl
    jr nc, 7$
6$: push hl
    ld hl, #_gB
    ld de, #_gA
    call gs_add
    pop hl
7$: djnz 5$
8$: ld a, (_jSign)
    or a, a
    ld hl, #_gB
    call nz, gs_neg                     ; a move left
    pop de                              ; the step of its drift
    push de
    ld hl, #_gB
    call gs_add
    pop de
    pop hl
    push hl
    push de
    inc hl                              ; its spread, past the span
    ld de, #_gB
    call gs_add
    pop hl
    ld de, #GSTEP
    add hl, de
    ex de, hl                           ; the steps of the next gradient
    pop hl
    ld bc, #GSTATE
    add hl, bc                          ; and state
    pop bc
    djnz 2$
    jp gs_stepWaves
  __endasm;
}

/* a dummy second, after the first: the first's value again */
static void insertMiddle (void) __naked
{
  __asm
    ld a, (_irqs)
    ld e, a
    ld d, #0
    ld hl, (_filling)
    add hl, de
    ld d, h
    ld e, l
    dec hl
    sub a, #2                           ; the values from the second on, one on
    jr z, 1$
    ld c, a
    ld b, #0
    lddr
1$: ld a, (hl)
    ld (de), a
    ret
  __endasm;
}

/* With the window still and nothing moving, once both tables have the
   strips' latest there is nothing to do. A move over STEP_MOST px is a jump.
   Then the values, and the VBlank's and the dummies' before the first change:
   the top line's. A table of plain strips - no gradient, no wave: a value
   each - has them written straight from the positions, past the program */
void GSL_stripsUpdate (unsigned int x) __naked
{
  (void)x;                              /* in HL */
  __asm
    ld a, (_stripCount)
    or a, a
    ret z
    ld de, (_stripsX)
    ld (_stripsX), hl
    or a, a
    sbc hl, de                          ; the move
    ld a, (_moving)
    or a, a
    jr nz, 2$
    ld a, h
    or a, l
    jr z, 1$
    ld a, #2                            ; moved: both tables behind
    ld (_stale), a
1$: ld a, (_stale)
    or a, a
    ret z
    dec a
    ld (_stale), a
2$: ld de, #STEP_MOST
    add hl, de
    ld a, h
    or a, a
    jr nz, 3$
    ld a, l
    cp a, #(2 * STEP_MOST + 1)
    jr nc, 3$
    cp a, #STEP_MOST                    ; a step - none, still with nothing
    jr nz, 4$                           ; moving
    ld a, (_moving)
    or a, a
    jr z, 5$
    ld a, l
4$: push af
    call _stepStrips
    pop bc
    ld a, (_gradients)
    ld c, a
    ld a, (_waves)
    or a, c
    jr z, 5$
    ld a, b
    call _stepRest
    jr 5$
3$: ld de, #-STEP_MOST                  ; a jump
    add hl, de
    call _jumpStrips
5$: ld a, (_gradients)                  ; strips of a value each: their values
    ld c, a                             ; straight from their positions, that
    ld a, (_waves)                      ; of the top one for the VBlank and
    or a, c                             ; the dummies too (53 cycles a strip)
    jr nz, 8$
    ld hl, #_at + 1
    ld de, (_filling)
    ld a, (_leading)
    ld b, a
    inc b
    ld a, (hl)
    neg
51$: ld (de), a
    inc de
    djnz 51$
    ld a, (_stripCount)
    dec a
    jr z, 7$
    ld b, a
52$: inc hl
    inc hl
    ld a, (hl)
    neg
    ld (de), a
    inc de
    djnz 52$
    jr 7$
8$: ld hl, (_filling)                   ; else by the program
    ld a, (_leading)
    ld e, a
    ld d, #0
    add hl, de
    ld (_fillOut), hl
    call _fillTable
    ld a, (_leading)
    or a, a
    jr z, 7$
    ld hl, (_filling)
    ld e, a
    ld d, #0
    add hl, de
    ld b, (hl)                          ; the top line value
    ld hl, (_filling)
6$: ld (hl), b
    inc hl
    dec a
    jr nz, 6$
7$: ld a, (_middle)
    or a, a
    call nz, _insertMiddle
    ld a, #1
    ld (_filled), a
    ret
  __endasm;
}

/* The frame's chain armed - or, with nothing to run, the dispatch put back
   on SMS_isr, whatever has used the shadow registers since */
void GSL_stripsVBlank (void) __naked
{
  __asm
    ld a, (_stripCount)
    or a, a
    jp z, _disarm
    ld a, (_filled)
    or a, a
    jr z, 1$
    ld hl, (_showing)                   ; the next frame filled: on show
    ld de, (_filling)
    ld (_showing), de
    ld (_filling), hl
    xor a, a
    ld (_filled), a
1$: ld hl, #_segTable + 1
    ld (_segNext), hl
    ld hl, (_showing)
    call _arm
    ld a, (_armed)
    or a, a
    ret nz
    inc a
    ld (_armed), a
    ld hl, #0x0010                      ; the line interrupt on, the first time
    jp _SMS_VDPturnOnFeature
  __endasm;
}

void GSL_stripsPause (void) __naked
{
  __asm
    ld hl, #0x0010                      ; the line interrupt off
    call _SMS_VDPturnOffFeature
    xor a, a
    ld (_armed), a
    jp _disarm
  __endasm;
}

unsigned int GSL_stripsTableSize (const void *table) __naked
{
  (void)table;                          /* in HL */
  __asm
    ld a, (hl)
    cp a, #GSL_STRIPS_V2
    jr z, 1$
    ld l, a                             ; version 1: 4 bytes a strip
    ld h, #0
    add hl, hl
    add hl, hl
    inc hl
    ex de, hl
    ret
1$: inc hl
    ld b, (hl)                          ; the strips
    inc hl
    ld de, #2
    inc b
    jr 4$
2$: inc hl
    ld a, (hl)                          ; the flags of a strip
    dec hl
    ld c, #4
    bit 2, a                            ; GSL_STRIP_GRADIENT: an end speed
    jr z, 3$
    inc c
    inc c
3$: bit 3, a                            ; GSL_STRIP_WAVE: a wave
    jr z, 31$
    inc c
    inc c
    inc c
    inc c
31$: bit 5, a                           ; GSL_STRIP_TAPER: another amplitude
    jr z, 32$
    inc c
32$: ld a, c
    add a, l
    ld l, a
    adc a, h
    sub a, l
    ld h, a
    ld a, c
    add a, e
    ld e, a
    adc a, d
    sub a, e
    ld d, a
4$: djnz 2$
    ret
  __endasm;
}

/* ---- init --------------------------------------------------------------- */

/* round(127 sin(2 pi j / 256)), j 0..64 */
static const unsigned char quarterSine[65] = {
  0, 3, 6, 9, 12, 16, 19, 22, 25, 28, 31, 34, 37, 40, 43, 46, 49, 51, 54, 57,
  60, 63, 65, 68, 71, 73, 76, 78, 81, 83, 85, 88, 90, 92, 94, 96, 98, 100,
  102, 104, 106, 107, 109, 111, 112, 113, 115, 116, 117, 118, 120, 121, 122,
  122, 123, 124, 125, 125, 126, 126, 126, 127, 127, 127, 127};

/* The table checked (gs_check), then each strip set up (gs_build): its
   steps, its values' interrupts, its part of the fill program, its gradient
   and its wave; then the chain (gs_chain). Then the first update. The
   checks come first, all of them, so that what is wrong with a table is the
   same whatever else is */
unsigned char GSL_stripsInit (const void *table, unsigned int x) __naked
{
  (void)table;                          /* in HL */
  (void)x;                              /* in DE */
  __asm
    push de                             ; x
    push hl                             ; the table
    ld a, (_armed)
    or a, a
    call nz, _GSL_stripsPause
    xor a, a
    ld (_stripCount), a                 ; nothing runs while this goes on
    ld hl, #0x0038                      ; the dispatch of crt0_strips there,
    ld a, (hl)                          ; 08 D9 E9: the shadow registers
    cp a, #0x08
    jr nz, 1$
    inc hl
    ld a, (hl)
    cp a, #0xD9
    jr nz, 1$
    inc hl
    ld a, (hl)
    cp a, #0xE9
1$: pop hl
    ld a, #GSL_STRIPS_NO_ISR
    jr nz, 9$
    push ix
    call gs_check
    or a, a
    call z, gs_build
    or a, a
    call z, gs_chain
    pop ix
    or a, a
    jr nz, 9$                           ; refused
    ld a, (_irqs)
    or a, a
    jr z, 9$                            ; the scroll never changes: nothing to run
    ld hl, #0
    ld (_stripsX), hl
    ld a, #2
    ld (_stale), a
    xor a, a
    ld (_filled), a
    ld hl, #_values
    ld (_filling), hl
    ld hl, #_values + 1 + IRQS_ROOM
    ld (_showing), hl
    ld hl, #gs_ret                      ; the line handler of SMSlib, should a line
    call _SMS_setLineInterruptHandler   ; interrupt ever reach SMS_isr: none
    ld l, #255                          ; the counter off till the first VBlank
    call _SMS_setLineCounter            ; starts it
    ld a, (_iCount)
    ld (_stripCount), a
    pop hl                              ; x
    call _GSL_stripsUpdate
    xor a, a
    ret
9$: pop hl
gs_ret:
    ret

    ; ---- the checks: A the answer. HL the table -----------------------------
gs_check:
    xor a, a
    ld (_iPlain), a
    ld de, #0xC000                      ; D: the flags version 2 has not; E: waves
    ld c, #GSL_STRIPS_MAX
    ld a, (hl)
    sub a, #GSL_STRIPS_V2
    jr z, 1$
    ld d, #0xFC                         ; version 1: the mode, nothing else
    ld c, #V1_STRIPS_MAX
    dec hl
1$: inc hl
    ld (_iV1), a
    ld a, (hl)                          ; the strips: 1 to the most
    inc hl
    ld (_iFirst), hl
    ld (_iCount), a
    ld b, a
    dec a
    cp a, c
    ld a, #GSL_STRIPS_BAD_COUNT
    ret nc
    ld a, (hl)                          ; the first on line 0
    or a, a
    jp nz, 8$
    ld c, a                             ; C: the least a line can be
2$: ld a, (_iV1)
    or a, a
    ld a, (hl)                          ; the line; version 1: the row
    jr z, 3$
    cp a, #SCREEN_ROWS
    jr nc, 8$
    add a, a
    add a, a
    add a, a
3$: cp a, c
    jr c, 8$                            ; not below the one before
    cp a, #SCREEN_LINES
    jr nc, 8$
    inc a
    ld c, a
    inc hl
    ld a, (hl)                          ; the flags
    inc hl
    inc hl
    inc hl
    ld (_iFlags), a
    and a, d
    jr nz, 9$                           ; one it cannot have
    ld a, (_iFlags)
    and a, #GSL_STRIP_MODE
    cp a, #3
    jr z, 9$
    ld a, (_iFlags)                     ; tapered, and no wave
    and a, #(GSL_STRIP_WAVE | GSL_STRIP_TAPER)
    cp a, #GSL_STRIP_TAPER
    jr z, 9$
    ld a, (_iFlags)
    and a, #GSL_STRIP_GRADIENT
    jr z, 4$
    inc hl                              ; its end speed
    inc hl
4$: ld a, (_iFlags)
    and a, #GSL_STRIP_WAVE
    jr z, 6$
    ld a, (_iFlags)
    and a, #GSL_STRIP_TAPER
    jr z, 41$
    push hl
    inc hl
    inc hl
    inc hl
    inc hl
    ld a, (hl)                          ; the amplitude of its last line
    pop hl
41$: or a, (hl)                         ; its amplitude: 1 to 31 px, either end
    dec a                               ; of a tapered one at the least
    cp a, #WAVE_MAX_PX
    jr nc, 7$
    inc hl
    ld a, (hl)                          ; its wavelength: 2 lines or more
    cp a, #2
    jr c, 7$
    inc hl
    inc hl
    inc hl
    ld a, e
    cp a, #WAVES
    ld a, #GSL_STRIPS_TOO_MANY
    ret z
    inc e
    ld a, (_iFlags)
    and a, #GSL_STRIP_TAPER
    jr z, 42$
    inc hl                              ; past the amplitude of its last line
    jr 6$
42$: ld a, (_iPlain)
    inc a
    ld (_iPlain), a
6$: dec b
    jp nz, 2$
    xor a, a
    ret
7$: ld a, #GSL_STRIPS_BAD_WAVE
    ret
8$: ld a, #GSL_STRIPS_BAD_ROWS
    ret
9$: ld a, #GSL_STRIPS_BAD_MODE
    ret

    ; ---- each strip set up: A the answer -------------------------------------
gs_build:
    ld a, #(WAVES - 1)                  ; the plain waves from the last page of
    ld (_iPage), a                      ; waveRam back, the tapered up to them
    ld hl, #_waveRam
    ld (_iRoom), hl
    ld a, (_iPlain)
    neg
    add a, #WAVES
    add a, h
    ld h, a
    ld (_iRoomEnd), hl
    xor a, a
    ld (_moving), a
    ld (_gradients), a
    ld (_waves), a
    ld (_iStrip), a
    ld hl, #_values + 2                 ; the interrupts of the changes: room for
    ld (_iIrqAt), hl                    ; two dummies before
    ld hl, #_program
    ld (_iProgram), hl
    ld hl, (_iFirst)
1$: call gs_line                        ; a strip: its line, flags, speed
    ld (_iLine), a
    inc hl
    ld a, (hl)
    ld (_iFlags), a
    inc hl
    ld e, (hl)
    inc hl
    ld d, (hl)
    inc hl
    ld (_iSpeed), de
    ld (_iExtra), hl                    ; its end speed, or its wave
    bit 2, a                            ; GSL_STRIP_GRADIENT
    jr z, 2$
    inc hl
    inc hl
2$: ld (_iWaveAt), hl
    bit 3, a                            ; GSL_STRIP_WAVE
    jr z, 3$
    inc hl
    inc hl
    inc hl
    inc hl
    bit 5, a                            ; GSL_STRIP_TAPER
    jr z, 3$
    inc hl
3$: ld (_iNext), hl
    ld a, (_iStrip)
    inc a
    ld b, a
    ld a, (_iCount)
    cp a, b
    ld a, #SCREEN_LINES                 ; the last: to the bottom of the screen
    call nz, gs_line                    ; else to the line of the next
    ld (_iEnd), a

    ld de, (_iSpeed)                    ; its motion: BC the factor, DE the drift
    ld bc, #0
    ld a, (_iFlags)
    and a, #GSL_STRIP_MODE
    jr nz, 4$
    ld b, d                             ; with the camera: the speed a factor
    ld c, e
    ld d, a
    ld e, a
    jr 5$
4$: dec a
    jr z, 5$                            ; on its own: a drift
    inc b                               ; over the stage: 1:1, and a drift
5$: ld a, d
    or a, e
    jr z, 6$
    ld a, #1
    ld (_moving), a
6$: ld a, (_iStrip)
    add a, a
    add a, #<_pSteps
    ld l, a
    ld a, #>_pSteps
    adc a, #0
    ld h, a
    call gs_column                      ; its steps
    call gs_atPtr
    xor a, a
    ld (de), a                          ; at 0
    inc de
    ld (de), a

    ld a, (_iEnd)                       ; its values, and their interrupts:
    ld d, a                             ; D the end, E the line of a value, C the
    ld a, (_iLine)                      ; lines to the next
    ld e, a
    ld c, #1
    ld a, (_iFlags)
    and a, #PER_LINE
    jr z, 7$
    ld a, (_iFlags)
    and a, #GSL_STRIP_HALF
    jr z, 8$
    inc c
    jr 8$
7$: ld a, d                             ; one value: the strip
    sub a, e
    ld c, a
8$: ld b, #0
    ld hl, (_iIrqAt)
9$: ld a, e
    cp a, d
    jr nc, 11$
    inc b
    or a, a
    jr z, 10$                           ; line 0: the VBlank writes it
    ld a, l
    cp a, #<(_values + 2 + GSL_STRIPS_IRQS_MAX)
    jp z, 99$                           ; past the interrupts
    ld a, e
    dec a
    ld (hl), a                          ; the line before: its interrupt
    inc hl
10$: ld a, e
    add a, c
    ld e, a
    jr 9$
11$: ld (_iIrqAt), hl
    ld a, b
    ld (_iSamples), a

    ld a, (_iFlags)                     ; its part of the program
    and a, #PER_LINE
    jp z, 30$                           ; one value
    and a, #GSL_STRIP_GRADIENT
    jr z, 20$
    ld a, (_iSamples)
    dec a                               ; the span of a gradient: its values less one
    jr nz, 12$
20$: ld a, (_iFlags)                    ; a wave, or a gradient of one value
    and a, #GSL_STRIP_WAVE
    jp z, 30$
    ld c, #OP_WAVE_ON
    ld a, (_iFlags)
    and a, #GSL_STRIP_TAPER
    jr z, 200$
    ld a, (_iSamples)                   ; one value: nothing to taper over
    dec a
    jp z, 30$
    ld c, #OP_TAPER_ON
200$: ld hl, (_iProgram)
    ld (hl), c
    inc hl
    call gs_atPtr
    inc de
    ld (hl), e
    inc hl
    ld (hl), d
    inc hl
    jp 25$

12$: ld c, a                            ; a gradient. C: the span
    ld a, (_gradients)
    cp a, #GRADIENTS_MAX
    jp z, 99$                           ; past the gradients
    ld hl, (_iExtra)
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a                             ; its end speed
    ld de, (_iSpeed)
    or a, a
    sbc hl, de                          ; less that of the top
    ld de, #0
    ld a, (_iFlags)
    and a, #GSL_STRIP_MODE
    jr z, 13$
    ex de, hl                           ; of a drift, not of a factor
13$: ld a, d                            ; HL: of the factor; DE: of the drift
    or a, e
    jr z, 14$
    ld a, #1
    ld (_moving), a
14$: push hl
    ex de, hl
    ld de, #_gB
    call gs_divmod                      ; gB: that of the drift, over the span
    pop hl
    ld de, #_gA
    call gs_divmod                      ; gA: the step of a px
    ld hl, #_gA
    call gs_neg
    ld b, #STEP_MOST
15$: ld hl, #_gB
    ld de, #_gA
    call gs_add                         ; gB: the step of a move of -8
    djnz 15$
    ld hl, #_gA
    call gs_neg
    ld a, (_gradients)
    ld l, a
    add a, a
    add a, a
    add a, l
    add a, #<_gSteps
    ld l, a
    ld a, #>_gSteps
    adc a, #0
    ld h, a
    call gs_gcolumn                     ; its steps
    ld a, (_gradients)
    ld l, a
    add a, a
    add a, l
    add a, a
    add a, #<_gState
    ld l, a
    ld a, #>_gState
    adc a, #0
    ld h, a
    push hl
    ld (hl), c                          ; its state: the span, and no spread
    ld b, #GSTATE - 1
16$: inc hl
    ld (hl), #0
    djnz 16$
    ld hl, (_iProgram)
    ld (hl), #OP_GRADIENT
    inc hl
    call gs_atPtr
    ld (hl), e
    inc hl
    ld (hl), d
    inc hl
    pop de
    ld (hl), e
    inc hl
    ld (hl), d
    inc hl
    ld (hl), c
    inc hl
    ld a, (_gradients)
    inc a
    ld (_gradients), a
    ld a, (_iFlags)
    and a, #GSL_STRIP_WAVE
    jr z, 31$
    ld (hl), #OP_WAVE_OVER              ; with a wave over it
    ld a, (_iFlags)
    and a, #GSL_STRIP_TAPER
    jr z, 24$
    ld (hl), #OP_TAPER_OVER
24$: inc hl
25$: ld a, (_waves)
    ld (hl), a
    inc hl
    ld a, (_iSamples)
    ld (hl), a
    inc hl
    ld (_iProgram), hl
    ld a, (_iFlags)
    and a, #GSL_STRIP_TAPER
    jr nz, 26$
    call gs_wave
    jr 32$
26$: ld de, (_iRoom)
    ld (hl), e
    inc hl
    ld (hl), d
    inc hl
    ld (_iProgram), hl
    call gs_taper
    or a, a
    ret nz                              ; it does not fit
    jr 32$
30$: ld hl, (_iProgram)                 ; one value: that of the strip
    ld (hl), #OP_UNIFORM
    inc hl
    call gs_atPtr
    inc de
    ld (hl), e
    inc hl
    ld (hl), d
    inc hl
31$: ld (_iProgram), hl
32$: ld hl, #_iStrip                    ; the next strip
    inc (hl)
    ld a, (_iCount)
    cp a, (hl)
    ld hl, (_iNext)
    jp nz, 1$
    ld hl, (_iProgram)
    ld (hl), #OP_END
    xor a, a
    ret
99$: ld a, #GSL_STRIPS_TOO_MANY
    ret

    ; ---- a wave: its px for each phase, and the steps of its phase ---------
gs_wave:
    ld a, (_iPage)                      ; its px: that page of waveRam
    add a, #>_waveRam
    ld d, a
    ld e, #<_waveRam
    ld hl, (_iWaveAt)
    ld c, (hl)                          ; C: the amplitude
    ld hl, #_quarterSine
    ld b, #65
1$: push bc                             ; the first quarter: the sine times
    push hl                             ; the amplitude over 127, rounded
    push de
    ld h, (hl)
    ld e, c
    call gs_mul8
    ld de, #63
    add hl, de
    ld e, d
    ld c, #127
    call gs_div24
    pop de
    ld a, l
    ld (de), a
    inc de
    pop hl
    inc hl
    pop bc
    djnz 1$
    ld h, d                             ; the second: the first, back
    ld l, e
    dec hl
    dec hl
    ld b, #63
2$: ld a, (hl)
    ld (de), a
    inc de
    dec hl
    djnz 2$
    ld b, #128                          ; the second half: the first, negated
3$: ld a, (hl)
    neg
    ld (de), a
    inc de
    inc hl
    djnz 3$
    ld hl, #_waveRam + 128              ; its page, for (ix + <waveRam)
    ld a, (_iPage)
    add a, h
    ld e, a
    ld a, (_iPage)
    dec a
    ld (_iPage), a
    ld a, (_waves)
    ld hl, #_wPage
    add a, l
    ld l, a
    adc a, h
    sub a, l
    ld h, a
    ld (hl), e

    ; the phase of a wave, and its steps: a value on, a frame on
gs_phase:
    ld de, #0
    ld hl, #_wPhase
    call gs_putW                        ; its phase: 0
    ld hl, (_iWaveAt)
    inc hl
    ld c, (hl)                          ; C: the wavelength
    ld hl, #0                           ; the step of a value: 65536 over it (131072
    ld e, #1                            ; a value every 2 lines)
    ld a, (_iFlags)
    and a, #GSL_STRIP_HALF
    jr z, 4$
    inc e
4$: call gs_div24
    ex de, hl
    ld (_tPer), de
    ld hl, #_wPerSample
    call gs_putW
    ld hl, (_iWaveAt)
    inc hl
    inc hl
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a                             ; the 8.8 lines a frame of the crests
    push hl
    bit 7, h
    call nz, gs_negHL
    ld e, h                             ; times 256 over the wavelength
    ld h, l
    ld l, #0
    call gs_div24
    pop de
    bit 7, d
    call z, gs_negHL                    ; crests down: the phase at a line falls
    ld a, h
    or a, l
    jr z, 5$
    ld a, #1
    ld (_moving), a
5$: xor a, a
    ld (_tBack), a
    ld a, (_iFlags)
    and a, #GSL_STRIP_TAPER
    jr z, 6$
    bit 7, h                            ; a tapered wave goes round the shorter
    jr z, 6$                            ; way: its steps in that order
    call gs_negHL
    ld a, #(TURN / 2 - 1)
    ld (_tBack), a
6$: ex de, hl
    ld hl, #_wPerFrame
    call gs_putW
    ld hl, #_waves
    inc (hl)
    ret

    ; ---- a tapered wave: its room (see waveRam). A the answer ----------------
    ; A value reaches a px at a phase of its quarter of the sine, where its
    ; height - in 2048ths of 127 px, from that of the top to that of the last in
    ; proportion - times the sine comes to it, rounded; it loses it at that
    ; phase from the end of the half turn, and the other half is the same,
    ; negated. Each phase falls between two steps of the turn: a pass over the
    ; values counts the changes of each step, and another, once it is known
    ; that they fit, puts them in. segTable, not yet made, has the counts and
    ; where each step is up to
gs_taper:
    call gs_phase
    ld a, (_iSamples)
    cp a, #(TAPER_MAX + 1)
    jp nc, gs_taperFull
    ld hl, (_iWaveAt)
    ld a, (hl)
    call gs_height
    ld (_tTop), hl
    push hl
    ld hl, (_iWaveAt)
    ld de, #4
    add hl, de
    ld a, (hl)
    call gs_height
    ld (_tBottom), hl
    pop de
    or a, a
    sbc hl, de
    push af
    call c, gs_negHL
    call gs_shl7
    ld e, #0
    ld a, (_iSamples)
    dec a
    ld c, a
    call gs_div24
    pop af
    call c, gs_negHL
    ld (_tStep), hl                     ; the step of the height, a value on
    xor a, a
    ld (_tPass), a
    ld hl, #_segTable + TURN
    ld b, #(TURN / 2)
1$: ld (hl), a
    inc hl
    djnz 1$
    call gs_taperPass                   ; the changes of each step
    ld hl, (_iRoom)
    ld de, #TAPER_HEAD
    add hl, de
    ld a, (_iSamples)
    ld e, a
    add hl, de                          ; past its px: the changes
    push hl
    ex de, hl
    ld ix, #_segTable
    ld hl, #_segTable + TURN
    ld b, #(TURN / 2)
2$: ld 0 (ix), e                        ; where those of each step go
    ld 1 (ix), d
    inc ix
    inc ix
    ld a, (hl)
    inc hl
    inc a                               ; and a 0 after them
    add a, e
    ld e, a
    jr nc, 3$
    inc d
3$: djnz 2$
    ld hl, (_iRoomEnd)
    or a, a
    sbc hl, de
    pop bc
    jp c, gs_taperFull                  ; past the room
    ld hl, (_iRoom)
    ld (hl), #0                         ; at the first step
    inc hl
    ld (hl), c                          ; the changes to the next: the first
    inc hl
    ld (hl), b
    inc hl
    ld (hl), c
    inc hl
    ld (hl), b
    inc hl                              ; its px, and the changes: 0, all of them
5$: ld (hl), #0
    inc hl
    ld a, l
    cp a, e
    jr nz, 5$
    ld a, h
    cp a, d
    jr nz, 5$
    ld (_tNext), hl
    ld a, #1
    ld (_tPass), a
    call gs_taperPass                   ; then each in its place
    ld hl, (_tNext)
    ld (_iRoom), hl                     ; the room of the next
    xor a, a
    ret

    ; a pass over its values: their changes counted, or, the second, in place,
    ; and their px at the first step
gs_taperPass:
    ld hl, (_tTop)
    call gs_shl7
    ld de, #64
    add hl, de
    ld (_tHeight), hl
    ld hl, #0x0080
    ld (_tPhase), hl
    ld hl, (_iRoom)
    ld de, #TAPER_HEAD
    add hl, de
    ld (_tPx), hl
    xor a, a
    ld (_tValue), a
1$: ld hl, #_tValue                     ; a value: from 1
    inc (hl)
    ld de, (_tBottom)
    ld a, (_iSamples)
    cp a, (hl)
    jr z, 3$                            ; the last: its height exact
    ld hl, (_tHeight)
    add hl, hl
    ld e, h
    ld a, #0
    adc a, a
    ld d, a
3$: ld ix, #_quarterSine
    ld hl, #0
    ld bc, #0x7F04                      ; B: the sines, 1 to 127. C: the high byte
4$: add hl, de                          ; of the height times one that makes a px
    ld a, h
    cp a, c
    jr nc, 10$
5$: djnz 4$
    ld hl, (_tPx)                       ; half a turn of its changes takes its px
    ld a, (_tPass)                      ; to their opposite: they are half of
    or a, a                             ; that, negated
    jr z, 6$
    xor a, a
    sub a, (hl)
    sra a
    ld (hl), a
6$: inc hl
    ld (_tPx), hl
    ld hl, (_tHeight)
    ld de, (_tStep)
    add hl, de
    ld (_tHeight), hl
    ld hl, (_tPhase)
    ld de, (_tPer)
    add hl, de
    ld (_tPhase), hl
    ld a, (_tValue)
    ld hl, #_iSamples
    cp a, (hl)
    jr nz, 1$
    ret

10$: push hl                            ; a px more from the phase, in the first
    push de                             ; quarter, of that sine, and less from
    push bc                             ; 129 less it
    ld a, #128
    sub a, b
11$: cp a, 0 (ix)
    jr z, 12$
    jr c, 12$
    inc ix
    jr 11$
12$: .db 0xDD, 0x7D                     ; ld a, ixl
    sub a, #<_quarterSine
    ld c, a                             ; C: the phase, 1 to 64
    ld a, (_tPhase + 1)
    ld b, a
    ld a, c
    sub a, b
    dec a
    call 20$
    ld a, c
    add a, b
    neg
    call 20$
    pop bc
    pop de
    pop hl
    ld a, c
    add a, #8
    ld c, a
    jr 5$

    ; a change, up, A half steps of the turn after the first step of the value:
    ; of the step that is, or, in the second half of the turn, of the one half a
    ; turn before, down. The other way round the turn, from the last step back,
    ; what goes up comes down, and in the other half: up again
20$: ld e, a
    and a, #0x80
    ld d, a
    ld a, (_tBack)
    ld l, a
    ld a, e
    rrca
    xor a, l
    and a, #(TURN / 2 - 1)
    ld l, a
    ld a, (_tPass)
    or a, a
    jr nz, 22$
    ld a, l
    add a, #<(_segTable + TURN)
    ld l, a
    ld a, #>(_segTable + TURN)
    adc a, #0
    ld h, a
    inc (hl)
    ret
22$: ld a, l
    add a, a
    add a, #<_segTable
    ld l, a
    ld a, #>_segTable
    adc a, #0
    ld h, a
    ld a, (_tValue)
    or a, d
    ld e, (hl)
    inc hl
    ld d, (hl)
    ld (de), a
    inc de
    ld (hl), d
    dec hl
    ld (hl), e
    ld hl, (_tPx)
    inc (hl)
    rlca
    ret nc
    dec (hl)
    dec (hl)
    ret

gs_taperFull:
    ld a, #GSL_STRIPS_TOO_MANY
    ret

    ; HL: A px (0 to 31) in 2048ths of 127, rounded
gs_height:
    add a, a
    add a, a
    add a, a
    ld h, a
    ld l, #63
    ld e, #0
    ld c, #127
    jp gs_div24

    ; HL (0 to 500) times 128
gs_shl7:
    srl h
    rr l
    ld a, #0
    rra
    ld h, l
    ld l, a
    ret

    ; ---- the chain: the dummies of the VBlank, and the counts --------------
gs_chain:
    ld hl, (_iIrqAt)
    ld de, #_values + 2
    or a, a
    sbc hl, de
    ld b, l                             ; B: the interrupts of the changes
    xor a, a
    ld (_leading), a
    ld (_middle), a
    ld c, a                             ; C: the count of the VBlank
    or a, b
    ld (_irqs), a
    ret z                               ; none: the scroll never changes
    ld hl, #_values                     ; the lines they come on
    ld a, (_values + 2)                 ; the line of the first change
    cp a, #2
    jr c, 1$
    sub a, #2                           ; two dummies before it, on R and
    srl a                               ; 2R + 1: R = (its line - 2) / 2
    ld c, a
    ld (hl), a
    inc hl
    add a, a
    inc a
    ld (hl), a
    dec hl
    ld a, #2
    jr 3$
1$: inc hl
    or a, a
    jr z, 2$
    ld (hl), #0                         ; on line 1: a dummy on line 0
    ld a, #1
    jr 3$
2$: inc hl                              ; on line 0: is the next on line 1?
    ld a, b
    dec a
    jr z, 21$
    ld a, (_values + 3)
    dec a
    jr z, 4$
21$: ld (hl), #1                        ; no: a dummy there, after it
    dec hl
    ld (hl), #0
    ld a, #1
    ld (_middle), a
    inc b
    jr 4$
3$: ld (_leading), a
    add a, b
    ld b, a
4$: ld a, b
    ld (_irqs), a
    ld a, c
    ld (_countStart), a
    inc hl                              ; each interrupt: the count the run-out
    ld ix, #_segTable + 1               ; after next reloads with, where it
    ld d, #0                            ; is not the one there already. D: the
5$: inc d                               ; interrupts since the last that set one
    ld a, b
    cp a, #3
    ld a, #255                          ; the last two: 255, never out
    jr c, 6$
    inc hl
    ld a, (hl)
    dec hl
    sub a, (hl)
    dec a
6$: cp a, c
    ld c, a
    jr nz, 7$
    ld a, b
    dec a
    jr nz, 8$
7$: ld -1 (ix), d
    ld 0 (ix), c
    inc ix
    inc ix
    ld d, #0
8$: inc hl
    djnz 5$
    ld -1 (ix), #0                      ; the end of the chain
    xor a, a
    ret

    ; ---- helpers ---------------------------------------------------------------

    ; A: the line of the strip at HL (version 1: of its row)
gs_line:
    ld a, (_iV1)
    or a, a
    ld a, (hl)
    ret z
    add a, a
    add a, a
    add a, a
    ret

    ; DE: the at of the strip
gs_atPtr:
    ld a, (_iStrip)
    add a, a
    add a, #<_at
    ld e, a
    ld a, #>_at
    adc a, #0
    ld d, a
    ret

    ; DE into a table of words (HL) at the place of the wave
gs_putW:
    ld a, (_waves)
    add a, a
    add a, l
    ld l, a
    adc a, h
    sub a, l
    ld h, a
    ld (hl), e
    inc hl
    ld (hl), d
    ret

    ; the steps of a strip (HL: its place in the row of a move of -8) for each
    ; move: BC its factor, DE its drift
gs_column:
    ex de, hl
    ld a, #STEP_MOST
1$: or a, a
    sbc hl, bc
    dec a
    jr nz, 1$
    ex de, hl
    ld a, #STEPS
2$: ld (hl), e
    inc hl
    ld (hl), d
    push bc
    ld bc, #(2 * GSL_STRIPS_MAX - 1)
    add hl, bc
    pop bc
    ex de, hl
    add hl, bc                          ; that of the next move: a px more
    ex de, hl
    dec a
    jr nz, 2$
    ret

    ; the steps of a gradient (HL: its place in the row of a move of -8) for each
    ; move, from gB, its step for -8, and gA, that of a px. C: its span
gs_gcolumn:
    ld b, #STEPS
1$: push bc
    push hl
    ex de, hl
    ld hl, #_gB
    ld bc, #GSTEP
    ldir
    pop hl
    ld bc, #(GSTEP * GRADIENTS_MAX)
    add hl, bc
    pop bc
    push hl
    ld hl, #_gB
    ld de, #_gA
    call gs_add                         ; that of the next move: a px more
    pop hl
    djnz 1$
    ret

    ; DE: HL (signed) over the span C, floored, as rem, quot and low (HL)
gs_divmod:
    push hl
    push de
    bit 7, h
    call nz, gs_negHL                   ; its size
    push hl
    ld e, #0
    call gs_div24
    pop de                              ; its size
    ex (sp), hl                         ; HL: where; the quotient on the stack
    ld (hl), a                          ; rem
    inc hl
    inc hl
    inc hl
    ld (hl), e                          ; low
    inc hl
    ld (hl), d
    dec hl
    dec hl
    pop de
    ld (hl), d                          ; quot
    dec hl
    ld (hl), e
    dec hl
    pop de
    bit 7, d
    ret z
    ; and negated if it is less than 0: falls into gs_neg

    ; HL: rem, quot, low negated, the remainder kept 0..span - 1 (C: the span)
gs_neg:
    ld a, (hl)
    or a, a
    jr z, 1$
    ld a, c
    sub a, (hl)
    ld (hl), a
    scf                                 ; one more off the quotient
1$: inc hl
    call 2$
    or a, a
2$: ld a, #0
    sbc a, (hl)
    ld (hl), a
    inc hl
    ld a, #0
    sbc a, (hl)
    ld (hl), a
    inc hl
    ret

    ; HL += DE, each rem, quot, low, the remainder kept 0..span - 1 (C: the
    ; span). HL and DE past them
gs_add:
    ld a, (de)
    add a, (hl)
    jr c, 1$
    cp a, c
    ccf
    jr nc, 2$
1$: sub a, c
    scf
2$: ld (hl), a
    inc hl
    inc de
    call 3$
    or a, a
3$: ld a, (de)
    adc a, (hl)
    ld (hl), a
    inc hl
    inc de
    ld a, (de)
    adc a, (hl)
    ld (hl), a
    inc hl
    inc de
    ret

    ; HL to DE, the step of a gradient: HL and DE past it
gs_copy5:
    ld b, #GSTEP
1$: ld a, (hl)
    ld (de), a
    inc hl
    inc de
    djnz 1$
    ret

    ; HL = -HL
gs_negHL:
    xor a, a
    sub a, l
    ld l, a
    sbc a, a
    sub a, h
    ld h, a
    ret

    ; HL = H x E
gs_mul8:
    ld l, #0
    ld d, l
    ld b, #8
1$: add hl, hl
    jr nc, 2$
    add hl, de
2$: djnz 1$
    ret

    ; HL = HL x DE, mod 65536: over the bits of DE (a factor) from its top
    ; one, a marker bit after its last - a factor is seldom over 9 bits, and
    ; often 0 (a strip on its own) or 256 (one with the stage): ~500 cycles,
    ; 0 and 256 next to none. A factor under 0: minus HL x its size
gs_mul16:
    bit 7, d
    jr z, gs_mul16u
    xor a, a
    sub a, e
    ld e, a
    sbc a, a
    sub a, d
    ld d, a
    call gs_mul16u
    jp gs_negHL
gs_mul16u:
    ld b, h
    ld c, l                             ; BC: HL
    ld hl, #0
    ld a, d
    or a, a
    jr nz, 1$
    or a, e
    ret z                               ; times 0
    ld d, e                             ; under 256: its 8 bits alone, the
    ld e, #0x80                         ; marker after them
    sla e
    rl d
    jr 3$
1$: dec a
    or a, e
    jr nz, 2$
    ld h, c                             ; 256: the low byte up
    ret
2$: scf                                 ; the marker after bit 0
    rl e
    rl d
3$: jr c, 5$                            ; the top bit out: the zeros before
4$: sla e                               ; it passed over
    rl d
    jr nc, 4$
5$: ld h, b                             ; for the top bit: BC
    ld l, c
6$: sla e                               ; each next bit: twice, and BC more
    rl d                                ; if set - but the marker, which
    jr c, 7$                            ; leaves DE empty
    add hl, hl
    jr 6$
7$: ld a, d
    or a, e
    ret z
    add hl, hl
    add hl, bc
    jr 6$

    ; E:HL over C: the quotient E:HL, the remainder A
gs_div24:
    xor a, a
    ld b, #24
1$: add hl, hl
    rl e
    rla
    jr c, 2$
    cp a, c
    jr c, 3$
2$: sub a, c
    inc l
3$: djnz 1$
    ret
  __endasm;
}
