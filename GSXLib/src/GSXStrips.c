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
   interrupt writes the value 61 cycles in. The counter
   (VDP register 10) reloads, when it runs out, with what
   the register holds then, so each interrupt can only set
   the count after next: the VBlank's count runs out twice
   to set the chain up - on R and 2R + 1: dummies, which
   write the scroll already showing, where no line needs
   one - and an interrupt sets the count only where it
   changes: within a run of lines it doesn't, and those
   interrupts are the short ones. The last sets 255,
   which never runs out in a frame.

   The colours a strip has of its own change between the
   line above it and its first: a cut. The palette takes
   three there with no trace on the screen, if they are
   written on the right cycles (measured on the same
   console with examples/gsxlib_line_colors); more take a
   line for each three, down the strip's first ones. To
   be on those cycles, the interrupt of a cut finds the
   CPU asleep in the one before it, and holds it for all
   its lines of colours, writing the scrolls of those
   lines on the way. The VBlank writes the top strip's.

   Which interrupts there are, what each is and the counts
   they set is the chain, a table init lays out. When the
   game moves a strip it is laid out again in another, and
   the VBlank that shows the first frame with the strip on
   its new line changes one for the other.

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
   it took twice the room, and SDCC's 32-bit arithmetic
   besides. examples/gsxlib_strips_test is the ROM it is
   checked with.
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
#define SEG_ROOM        192     /* the chain's table: 11 bytes a strip at the most */
#define CUT_FIRST       4       /* the first line a cut can be on */

/* a strip's record, by columns: strips[S_x + strip], and one more line, 192,
   past the last. Plain numbers: sdasz80 takes a displacement in parentheses
   for an address */
#define S_COLUMN        17              /* GSL_STRIPS_MAX + 1 */
#define S_LINE          0               /* its first line */
#define S_STEP          17              /* lines from a value to the next: 1, 2; 0 one value */
#define S_RUN           34              /* the lines of the run of cuts it starts, and: */
#define RUN_LINES       0x3F
#define RUN_BOUND       0x40            /* it starts on a line of the run before */
#define RUN_TWO         0x80            /* its cut is of two colours */
#define S_COUNT         51              /* where program has its values' count, 0 one
                                           value, HEIGHT_FIXED a count no move changes */
#define HEIGHT_FIXED    0xFF
#define S_CUT           68              /* where colors has its colours: 0 none */
#define S_CUT_LINES     85              /* and how many lines of them */
#define S_COLUMNS       6

/* what each interrupt of the chain is (gs_put): the ones of a strip's line, a
   cut's - the sync, with a scroll to write or without, and the run it sleeps
   for, or a cut of two colours by itself - and the end */
#define I_LINE          0
#define I_SYNC          1
#define I_SYNC_VALUE    2
#define I_PAIR          3
#define I_END           4
#define I_RUN           5
#define I_NONE          6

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

static unsigned char strips[S_COLUMNS * S_COLUMN];

/* The colours: five times the top strip's lines of them, then each line - an
   entry and three colours -, for the VBlank; then the runs of cuts, down the
   screen: four times the run's lines and one, then each line as the top's
   and 1 if the one after it has a scroll of its own */
static unsigned char colors[GSL_STRIPS_COLORS_ROOM];
static unsigned char *cutNext;              /* the next run */

/* The chain: each interrupt of a frame writes its value of the table being
   shown (values[t][1 + i]; [0] is the VBlank's), and a run of cuts those of
   its lines; irqs values in all, the VBlank's dummies' with them. segTable:
   the count the VBlank starts and the interrupts to the first that sets one;
   then, for each that does, the count and the interrupts to the next - 0 where
   the next is none like them: its handler follows, a cut's or, past the last,
   GSL_stripsIdle. After a cut's handler, the counts it sets - a sync's and its
   run's, or the pair's - and the interrupts to the next again. One table is
   shown while a move of the strips lays the other out */
static unsigned char irqs;
/* how far the chain is laid out: its columns, L_x. A move keeps in laidTo what
   it was before the strip above the first that moves, laidStrip, with its place
   in the table: the next one goes on from there */
static unsigned char lay[9];
#define L_LEADING       _lay + 0        /* dummies before the first change */
#define L_MIDDLE        _lay + 1        /* a dummy second, after the first */
#define L_FIRST         _lay + 2        /* 0 no interrupt yet, 1 one on line 0, 2 */
#define L_FREE          _lay + 3        /* the first line no run writes the scroll of */
#define L_LAST          _lay + 4        /* the line of the last interrupt */
#define L_WHAT          _lay + 5        /* what the last two are */
#define L_REG           _lay + 7        /* the count register 10 has */
#define L_SINCE         _lay + 8        /* the interrupts since one set it */
#define LAY             9
static unsigned char laidTo[LAY];
static unsigned char laidAt;
static unsigned char laidStrip;             /* 0xFF: none */
static unsigned char segTable[2][SEG_ROOM];
static unsigned char *segShown;
static unsigned char *segBack;
static unsigned char laid;                  /* segBack is the next frame's */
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
static unsigned char iTop;                  /* the top strip has colours */
static unsigned int iSpeed;
static const unsigned char *iExtra;         /* the strip's end speed, or wave */
static const unsigned char *iWaveAt;
static const unsigned char *iNext;
static unsigned char *iProgram;
static unsigned char *iRun;                 /* the run of cuts open: where it starts */
static unsigned char iRunLines;             /* its lines; 0: none open */
static unsigned char *iRunAt;               /* the column of the strip that starts it */
static unsigned char iJoins;                /* the next cut goes on with it */
static unsigned char lValues;               /* the values of all the strips */
static unsigned char lSync;                 /* a sync has a scroll to write */
static unsigned char lMark;                 /* the strip to keep how far it is at */
static unsigned char mFirst, mCount, mBy;   /* a move: its strips, and lines down */
static unsigned char mValues;               /* the values of the two it makes taller or
                                               shorter */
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

extern volatile _Bool VDPBlank;             /* SMSlib's: a VBlank came since the last wait */

/* ---- the interrupt ------------------------------------------------------ */

/* The handlers come in with the shadow registers in - HL' themselves, DE'
   the next value, B' the interrupts to the next one that sets a count, C'
   the VDP's control port - 25 cycles after the Z80 starts taking the
   interrupt. GSL_stripsIdle is anything with no strip's line due: SMS_isr,
   with the registers the interrupt found; and, on a VBlank the main loop isn't
   waiting for - its frame has taken longer: SMS_waitForVBlank clears VDPBlank
   while it waits -, the frame on show armed again, or the whole screen would
   have the scroll and the colours the last strip left. The frame's first
   handler checks it is not the VBlank's (a frame armed too late leaves the
   dispatch on it), then is as the rest: the value written 61 cycles in (96 the
   first), the interrupt taken off, and, where it sets one, the count after
   next. 113 cycles, 217 with a count (236 the last before a cut, and of all),
   the first 35 more.

   The colours change between the picture of a line and the next one's: a
   Master System 2 draws nothing for ~54 cycles, and takes three colours then,
   16 cycles apart, if the first is written 200 to 209 cycles after the
   interrupt of the line before the cut comes, two 24 apart from 188 to 217
   (examples/gsxlib_line_colors). Three need the CPU waiting: an interrupt two
   lines before the cut's (gs_hSync) sleeps till the next one, whose handler
   (gs_hCut) then holds the CPU for as many lines as the run has, 228 cycles
   each, with the scroll of each line on the way. Two take the interrupt as
   it comes (gs_hPair), up to 23 cycles late */
void GSL_stripsIdle (void) __naked
{
  __asm
    ld a, (_armed)
    or a, a
    jr z, 1$                            ; nothing runs
    ld a, (_VDPBlank)
    or a, a
    jr nz, 2$
1$: exx
    ex af, af'                          ; '
    jp _SMS_isr
2$: in a, (0x7E)
    cp a, #0xC0
    jr c, 1$                            ; not the VBlank
    exx
    ex af, af'                          ; '
    call _SMS_isr
    push af
    push bc
    push de
    push hl
    ld hl, (_showing)
    call _arm
    pop hl
    pop de
    pop bc
    pop af
    ret

_gs_hFirst::
    in a, (0x7E)                        ; the V counter: no flag touched
    cp a, #0xC0
    jr nc, _GSL_stripsIdle              ; the VBlank interrupt
    ld hl, #_gs_hRun                    ; then the rest of the chain
_gs_hRun::                              ; 25
    ld a, (de)                          ; 7
    out (0xBF), a                       ; 11
    ld a, #0x88                         ; 7  register 8, the horizontal scroll
    out (0xBF), a                       ; 11 61 in: shows from the next line
    in a, (0xBF)                        ; 11 the interrupt taken off
    inc de                              ; 6
    djnz gs_hBack                       ; 13
gs_hCount:
    ld hl, (_segNext)                   ; 16 this one sets a count
    outi                                ; 16
    ld a, #0x8A                         ; 7  register 10, the line counter
    out (0xBF), a                       ; 11
    ld b, (hl)                          ; 7  the interrupts to the next that does
    inc hl                              ; 6
    inc b                               ; 4
    dec b                               ; 4
    jr nz, gs_hMore                     ; 7
gs_hOther:
    ld a, (hl)                          ; 7  the next: of a cut, or the end of the
    inc hl                              ; 6  chain
    ld b, (hl)                          ; 7
    inc hl                              ; 6
    ld (_segNext), hl                   ; 16
    ld h, b                             ; 4
    ld l, a                             ; 4
gs_hBack:
    exx                                 ; 4
    ex af, af'                          ; 4 '
    ei                                  ; 4
    ret                                 ; 10
gs_hMore:
    ld (_segNext), hl                   ; 16
    ld hl, #_gs_hRun                    ; 10
    exx
    ex af, af'                          ; '
    ei
    ret

    ; the line before a cut, just woken: its count (B, from gs_hSync),
    ; its scroll, and the lines of colours of the run, each at the end of a line
_gs_hCut::                              ; 25
    ld a, (de)                          ; 7
    out (0xBF), a                       ; 11
    ld a, #0x88                         ; 7
    out (0xBF), a                       ; 11
    in a, (0xBF)                        ; 11
    out (c), b                          ; 12
    ld a, #0x8A                         ; 7
    out (0xBF), a                       ; 11
    ld hl, (_cutNext)                   ; 16
    ld b, (hl)                          ; 7  four times the lines, and one
    inc hl                              ; 6
    outi                                ; 16 the entry
    ld a, #0xC0                         ; 7  the palette
    out (0xBF), a                       ; 11
    dec c                               ; 4  the data port
    nop                                 ; 4
    nop                                 ; 4
    jp 5$                               ; 10 187
3$: ld a, (hl)                          ; 7  a line more: on to its scroll, if it
    inc hl                              ; 6  has one
    add a, e                            ; 4
    ld e, a                             ; 4
    ld a, d                             ; 4
    adc a, #0                           ; 7
    ld d, a                             ; 4
    ld a, (de)                          ; 7
    out (0xBF), a                       ; 11
    ld a, #0x88                         ; 7
    out (0xBF), a                       ; 11
    ld a, (hl)                          ; 7  its entry
    inc hl                              ; 6
    out (0xBF), a                       ; 11
    ld a, #0xC0                         ; 7
    out (0xBF), a                       ; 11
    ld a, #2                            ; 7
4$: dec a                               ; 4
    jr nz, 4$                           ; 12, 7: 34
    ld a, (hl)                          ; 7
    jr 5$                               ; 12: 167
5$: outi                                ; 16 203 cycles in, 219 and 235
    outi                                ; 16
    outi                                ; 16
    djnz 3$                             ; 13: 228 a line
    ld a, (hl)                          ; 7  243 in: the line after the last, 15
    inc hl                              ; 6
    ld (_cutNext), hl                   ; 16
    inc de                              ; 6  past the scroll of the last
    or a, a                             ; 4
    jr z, 6$                            ; 12
    ld a, (de)                          ; 7  the next line has its own: there is no
    inc de                              ; 6  interrupt for it, it would be let in
    out (0xBF), a                       ; 11 too late to set a count
    ld a, #0x88                         ; 7
    out (0xBF), a                       ; 11
6$: ld hl, (_segNext)                   ; 16
    ld b, (hl)                          ; 7
    inc hl                              ; 6
    inc c                               ; 4
    inc b                               ; 4
    dec b                               ; 4
    jr z, gs_hOther                     ; 7
    ld (_segNext), hl                   ; 16
    ld hl, #_gs_hRun                    ; 10
    exx                                 ; 4
    ex af, af'                          ; 4 '
    ei                                  ; 4
    ret                                 ; 10 199 cycles into that line at the most

    ; two lines before a cut: its count, that of the next for it, and to sleep.
    ; Asleep 183 cycles in, 141 with no scroll to write: the interrupt before,
    ; on the line above, lets it in up to 31 late
_gs_hSyncValue::
    ld a, (de)                          ; 7
    out (0xBF), a                       ; 11
    ld a, #0x88                         ; 7
    out (0xBF), a                       ; 11
    inc de                              ; 6
_gs_hSync::
    in a, (0xBF)                        ; 11
    ld hl, (_segNext)                   ; 16
    outi                                ; 16
    ld a, #0x8A                         ; 7
    out (0xBF), a                       ; 11
    ld b, (hl)                          ; 7
    inc hl                              ; 6
    ld (_segNext), hl                   ; 16
    ld hl, #_gs_hCut                    ; 10
    exx                                 ; 4
    ex af, af'                          ; 4 '
    ei                                  ; 4
    halt                                ; 4
    ret

    ; a cut of two colours by itself, on the line before it
_gs_hPair::                             ; 25
    ld a, (de)                          ; 7
    out (0xBF), a                       ; 11
    ld a, #0x88                         ; 7
    out (0xBF), a                       ; 11
    in a, (0xBF)                        ; 11
    inc de                              ; 6
    ld hl, (_cutNext)                   ; 16
    inc hl                              ; 6
    outi                                ; 16 the entry
    ld a, #0xC0                         ; 7
    out (0xBF), a                       ; 11
    dec c                               ; 4
    jr 6$                               ; 12
6$: jr 7$                               ; 12
7$: jr 8$                               ; 12
8$: outi                                ; 16 190 cycles in, and 214
    nop                                 ; 4
    nop                                 ; 4
    outi                                ; 16
    inc hl                              ; 6  the third is as it was
    inc hl                              ; 6
    ld (_cutNext), hl                   ; 16
    inc c                               ; 4
    jp gs_hCount                        ; 10
  __endasm;
}

/* the frame's chain armed: the top strip's scroll, its colours - the ones the
   cuts change -, the VBlank's count, the dispatch on its first interrupt. v:
   the table to show */
static void arm (const unsigned char *v) __naked
{
  (void)v;                              /* in HL */
  __asm
    di
    ld a, (hl)                          ; the scroll of the top strip
    out (0xBF), a
    ld a, #0x88
    out (0xBF), a
    inc hl
    push hl                             ; the value of the first interrupt
    ld hl, #_colors
    ld b, (hl)                          ; five times its lines of colours
    inc hl
    ld a, b
    or a, a
    jr z, 2$
    ld c, #0xBF
1$: outi                                ; the entry
    ld a, #0xC0
    out (0xBF), a
    dec c
    outi
    outi
    outi
    inc c
    djnz 1$
2$: ld (_cutNext), hl                   ; the runs of cuts, past them
    ld hl, (_segShown)
    ld a, (hl)
    out (0xBF), a
    ld a, #0x8A
    out (0xBF), a
    inc hl
    ld a, (hl)
    inc hl
    ld (_segNext), hl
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
    ld a, (L_LEADING)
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
    ld a, (L_LEADING)
    ld e, a
    ld d, #0
    add hl, de
    ld (_fillOut), hl
    call _fillTable
    ld a, (L_LEADING)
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
7$: ld a, (L_MIDDLE)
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
    ld a, (_laid)
    or a, a
    jr z, 1$
    ld hl, (_segBack)                   ; and its chain, if the strips moved
    ld de, (_segShown)
    ld (_segShown), hl
    ld (_segBack), de
    xor a, a
    ld (_laid), a
1$: ld hl, (_showing)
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

/* Strips strip.. on by as many lines as take the first to line: their lines
   shifted, the table's rules checked on what changes (gs_fits), and the chain
   laid out again from the strip above them on (gs_lay), in the table that is
   not on show. ~5,000 cycles with 2 strips and ~7,000 with 7, when it goes on
   from where the last move did; up to ~3,000 if they can't move */
unsigned char GSL_stripsMove (unsigned char strip, unsigned char count, unsigned char line) __naked
{
  (void)strip;                          /* in A */
  (void)count;                          /* in L */
  (void)line;                           /* on the stack, taken off here */
  __asm
    ld c, a
    ld b, l
    pop de
    ld hl, #0
    add hl, sp
    ld a, (hl)
    inc sp
    push de
    ld e, a                             ; E: the line
    ld a, (_stripCount)
    ld d, a
    ld a, c
    or a, a
    jp z, 9$                            ; the top one stays there
    ld a, b
    or a, a
    jp z, 9$
    cp a, #(GSL_STRIPS_MAX + 1)
    jp nc, 9$
    add a, c
    jp c, 9$
    dec a
    cp a, d
    jp nc, 9$                           ; past the last, or nothing runs
    push ix
    push iy
    ld iy, #_strips - 1                 ; IY: the strip above them
    ld l, b
    ld b, #0
    add iy, bc
    ld a, c
    ld (_mFirst), a
    ld a, l
    ld (_mCount), a
    ld c, a
    push iy
    pop ix
    add ix, bc                          ; IX: the last of them
    ld a, S_COUNT (iy)                  ; these two change height: not one whose
    inc a                               ; values are set up at init
    jr z, 8$
    ld a, S_COUNT (ix)
    inc a
    jr z, 8$
    ld a, e
    sub a, S_LINE + 1 (iy)
    ld (_mBy), a
    call gs_samples
    ld e, a
    call gs_samplesAbove
    add a, e
    ld (_mValues), a
    call gs_shift
    call gs_fits
    jr nz, 7$
    call gs_samples
    ld d, a                             ; D: the values of the last, E: above
    call gs_samplesAbove
    ld e, a
    ld hl, #_mValues
    ld a, (_lValues)
    sub a, (hl)
    add a, d
    add a, e
    cp a, #(GSL_STRIPS_IRQS_MAX + 2)
    jr nc, 7$                           ; past the interrupts
    ld (_lValues), a
    ld a, S_COUNT (ix)                  ; the counts of theirs in the program
    ld b, d
    call gs_setCount
    ld a, S_COUNT (iy)
    ld b, e
    call gs_setCount
    ld a, (_mFirst)
    dec a
    call gs_lay
    ld (_filled), a                     ; 0: a frame filled before is not shown
    ld a, #2
    ld (_stale), a
    pop iy
    pop ix
    xor a, a
    ret
7$: ld a, (_mBy)                        ; as they were
    neg
    ld (_mBy), a
    call gs_shift
8$: pop iy
    pop ix
9$: ld a, #GSL_STRIPS_BAD_MOVE
    ret

    ; the lines of the strips that move, on by mBy. IY: the one above them
gs_shift:
    push iy
    pop hl
    ld a, (_mCount)
    ld b, a
    ld a, (_mBy)
    ld c, a
1$: inc hl
    ld a, (hl)
    add a, c
    ld (hl), a
    djnz 1$
    ret

    ; the count of the values of a strip, B, in the program, if it is there
gs_setCount:
    or a, a
    ret z
    ld hl, #_program
    add a, l
    ld l, a
    adc a, h
    sub a, l
    ld h, a
    ld (hl), b
    ret

    ; A: the values of the strip above (IY), or of IX. Only A
gs_samplesAbove:
    push ix
    push iy
    pop ix
    call gs_samples
    pop ix
    ret
gs_samples:
    ld a, S_STEP (ix)
    cp a, #1
    jr c, 2$
    ld a, S_LINE + 1 (ix)
    jr z, 1$
    sub a, S_LINE (ix)                  ; one every 2 lines
    inc a
    srl a
    ret
1$: sub a, S_LINE (ix)                  ; one a line
    ret
2$: inc a                               ; one
    ret

    ; whether the strips that moved are where they can be: Z if so. Down the
    ; screen; no cut above line CUT_FIRST, nor on the line after those a run
    ; writes the scroll of; and none on one of these, but those that are there
    ; since init, which move with it. IY: the strip above them, IX: their last.
    ; Only what changes is checked: the first, against the ones above, and the
    ; one after the last
gs_fits:
    bit 6, S_RUN + 1 (iy)               ; RUN_BOUND
    jp nz, 9$
    ld d, S_LINE + 1 (iy)               ; D: the line of the first
    ld a, S_LINE (iy)
    cp a, d
    jp nc, 9$
    ld a, S_LINE (ix)
    cp a, #SCREEN_LINES
    jp nc, 9$
    cp a, d
    jp c, 9$
    push iy                             ; C: the line past the last run above, or
    pop hl                              ; line 1
    ld a, (_mFirst)
    ld b, a
    ld c, #1
    call gs_pastRun
    ld a, d
    cp a, c
    jp c, 9$
    jr nz, 1$
    ld a, S_RUN + 1 (iy)
    and a, #RUN_LINES
    jp nz, 9$
1$: ld a, d
    cp a, #CUT_FIRST
    jr nc, 4$
    push iy
    ld a, (_mCount)
    ld b, a
2$: inc iy
    ld a, S_RUN (iy)
    and a, #RUN_LINES
    jr z, 3$
    ld a, S_LINE (iy)
    cp a, #CUT_FIRST
    jr c, 8$
3$: djnz 2$
    pop iy
4$: push ix                             ; the same past the last
    pop hl
    ld a, (_mCount)
    ld b, a
    call gs_pastRun
    ld a, S_LINE + 1 (ix)
    cp a, #SCREEN_LINES
    jr z, 6$
    bit 6, S_RUN + 1 (ix)               ; RUN_BOUND
    jr nz, 9$
    ld e, a
    ld a, S_LINE (ix)
    cp a, e
    jr nc, 9$
    ld a, e
    cp a, c
    jr c, 9$
    jr nz, 7$
    ld a, S_RUN + 1 (ix)
    and a, #RUN_LINES
    jr nz, 9$
    ret
6$: ld a, #(SCREEN_LINES + 1)           ; the last of a run on the screen
    cp a, c
    jr c, 9$
7$: xor a, a
    ret
8$: pop iy
9$: or a, #1
    ret

    ; C: the first line past the last run among the B strips from HL up, or as
    ; it was with none
gs_pastRun:
    push de
    ld de, #S_RUN
    add hl, de
1$: ld a, (hl)
    and a, #RUN_LINES
    jr nz, 2$
    dec hl
    djnz 1$
    pop de
    ret
2$: or a, a
    sbc hl, de
    add a, (hl)
    inc a
    ld c, a
    pop de
    ret
  __endasm;
}

/* The strip's lines of colours one by one, in colors: the VBlank and the cuts
   write what is there. ~400 cycles with one, ~100 for each one more */
unsigned char GSL_stripsSetColor (unsigned char strip, unsigned char entry, unsigned char color) __naked
{
  (void)strip;                          /* in A */
  (void)entry;                          /* in L */
  (void)color;                          /* on the stack, taken off here */
  __asm
    ld b, a
    ld c, l                             ; C: the entry
    pop de
    ld hl, #0
    add hl, sp
    ld a, (hl)
    inc sp
    push de
    ld d, a                             ; D: the colour
    ld e, #0                            ; E: those changed
    ld a, (_stripCount)
    ld l, a
    ld a, b
    cp a, l
    jr nc, 9$                           ; none like it, or nothing runs
    ld hl, #_strips + S_CUT
    add a, l
    ld l, a
    adc a, h
    sub a, l
    ld h, a
    ld a, (hl)
    or a, a
    jr z, 9$                            ; no colours
    push de
    ld de, #S_COLUMN
    add hl, de
    ld e, b                             ; E: the strip
    ld b, (hl)                          ; B: its lines of them
    ld hl, #_colors
    add a, l
    ld l, a
    adc a, h
    sub a, l
    ld h, a
    ld a, e
    pop de
1$: push af
    ld a, c
    sub a, (hl)
    cp a, #3
    jr nc, 2$
    push hl
    inc a
    add a, l
    ld l, a
    adc a, h
    sub a, l
    ld h, a
    ld (hl), d
    pop hl
    inc e
2$: inc hl
    inc hl
    inc hl
    inc hl
    pop af
    or a, a
    jr z, 3$                            ; the top strip: one after the other
    inc hl
3$: djnz 1$
9$: ld a, e
    ret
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
1$: push hl
    inc hl
    ld b, (hl)                          ; the strips
    inc hl
    inc b
    jr 3$
2$: call gs_next
3$: djnz 2$
    pop de
    or a, a
    sbc hl, de
    ex de, hl
    ret

    ; HL: the strip after that at HL
gs_next:
    call gs_extra
    bit 6, c
    ret z
    ld a, (hl)                          ; its lines of colours, 4 bytes each
    inc hl
    push de
    ld e, a
    ld d, #0
    add hl, de
    add hl, de
    add hl, de
    add hl, de
    pop de
    ret

    ; HL: the colours of the strip at HL, or, with none, the next strip. C: its
    ; flags
gs_extra:
    inc hl
    ld c, (hl)
    inc hl
    inc hl
    inc hl
    bit 2, c                            ; GSL_STRIP_GRADIENT: an end speed
    jr z, 1$
    inc hl
    inc hl
1$: bit 3, c                            ; GSL_STRIP_WAVE: a wave
    jr z, 2$
    inc hl
    inc hl
    inc hl
    inc hl
2$: bit 5, c                            ; GSL_STRIP_TAPER: another amplitude
    ret z
    inc hl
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

/* The table checked (gs_check), then each strip set up (gs_build): its line,
   its steps, its part of the fill program, its gradient and its wave; then the
   colours (gs_colors) and the chain (gs_lay). Then the first update. The
   checks come first, all that can, so that what is wrong with a table is the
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
    push iy
    ld de, #_segTable
    ld (_segBack), de
    ld de, #_segTable + SEG_ROOM
    ld (_segShown), de
    call gs_check
    or a, a
    call z, gs_build
    or a, a
    call z, gs_colors
    or a, a
    call z, gs_layAll
    pop iy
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
    ld (_iTop), a
    ld de, #0x8000                      ; D: the flags version 2 has not; E: waves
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
    jp nc, 8$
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
6$: ld a, (_iFlags)
    and a, #GSL_STRIP_COLORS
    call nz, gs_checkColors
    ret nz
    dec b
    jp nz, 2$
    xor a, a
    ret
7$: ld a, #GSL_STRIPS_BAD_WAVE
    ret
8$: ld a, #GSL_STRIPS_BAD_ROWS
    ret
9$: ld a, #GSL_STRIPS_BAD_MODE
    ret

    ; the colours of a strip, HL at them, C its line plus 1: Z, and HL past
    ; them, or A the answer. 1 to COLOR_LINES lines, each an entry with two more
    ; after it, on the palette. The top strip has them if any does, for they are
    ; what the VBlank puts back; no cut above line CUT_FIRST, where the chain is
    ; not up yet. One of two colours: of a cut of one line
gs_checkColors:
    push bc
    push de
    ld b, (hl)                          ; B: the lines
    inc hl
    ld d, #0x60                         ; D: what the entries cannot have
    ld a, c
    dec a
    jr nz, 1$
    inc a                               ; the top strip
    ld (_iTop), a
    ld d, #(0x60 | RUN_TWO)
    jr 2$
1$: cp a, #CUT_FIRST
    jr c, 9$
    ld a, (_iTop)
    or a, a
    jr z, 9$
2$: ld a, b
    dec a
    jr z, 3$                            ; one: of two colours, maybe
    ld d, #(0x60 | RUN_TWO)
    cp a, #GSL_STRIPS_COLOR_LINES
    jr nc, 9$
3$: ld a, (hl)
    and a, d
    jr nz, 9$
    ld a, (hl)
    and a, #0x1F
    cp a, #30
    jr nc, 9$
    inc hl
    inc hl
    inc hl
    inc hl
    djnz 3$
    xor a, a
    jr 10$
9$: ld a, #GSL_STRIPS_BAD_COLORS
    or a, a
10$: pop de
    pop bc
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
    ld hl, #_program
    ld (_iProgram), hl
    ld hl, (_iFirst)
1$: push hl                             ; a strip: its line, flags, speed
    call gs_next
    ld (_iNext), hl
    pop hl
    call gs_line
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
    ld hl, (_iNext)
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

    ld a, (_iLine)                      ; its values: one, or one a line, or
    ld c, a                             ; one every 2. C: its line
    ld a, (_iEnd)
    sub a, c
    ld b, a                             ; B: the values
    ld a, (_iFlags)
    ld e, #0                            ; E: the lines from one to the next
    and a, #PER_LINE
    jr nz, 7$
    ld b, #1
    jr 8$
7$: inc e
    ld a, (_iFlags)
    and a, #GSL_STRIP_HALF
    jr z, 8$
    inc e
    inc b
    srl b
8$: ld a, b
    ld (_iSamples), a
    ld hl, #_strips                     ; its record
    ld a, (_iStrip)
    add a, l
    ld l, a
    adc a, h
    sub a, l
    ld h, a
    ld (hl), c                          ; S_LINE
    ld a, e
    ld de, #S_COLUMN
    add hl, de
    ld (hl), a                          ; S_STEP
    add hl, de
    ld (hl), d                          ; S_RUN: none, till gs_colors
    add hl, de
    ld a, (_iFlags)
    and a, #(GSL_STRIP_GRADIENT | GSL_STRIP_TAPER)
    ld a, #HEIGHT_FIXED
    jr nz, 9$
    ld a, (_iFlags)
    and a, #GSL_STRIP_WAVE
    jr z, 9$
    ld a, (_iProgram)                   ; a plain wave: the count of its operation
    sub a, #<_program
    add a, #4
9$: ld (hl), a                          ; S_COUNT
    add hl, de
    ld a, (_iFlags)
    and a, #GSL_STRIP_COLORS            ; S_CUT: it has them, and gs_colors says
    ld (hl), a                          ; where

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
    ld e, a                             ; the record past the last: line 192, and
    ld d, #0                            ; no run
    ld hl, #_strips
    add hl, de
    ld (hl), #SCREEN_LINES
    ld de, #S_RUN
    add hl, de
    ld (hl), d
    ld ix, #_strips                     ; the values of all of them, that of line
    ld a, (_iCount)                     ; 0 too
    ld b, a
    ld c, #0
33$: call gs_samples
    add a, c
    ld c, a
    inc ix
    djnz 33$
    ld (_lValues), a
    cp a, #(GSL_STRIPS_IRQS_MAX + 2)
    jr nc, 99$                          ; past the interrupts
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

    ; ---- the colours: of the top strip, then the runs of cuts. A the answer --
    ; A run takes a byte, and each of its lines four of colours and one: whether
    ; the next has a scroll of its own. A cut that starts on the last line of the
    ; one before or on the next goes on with its run, that line between writing
    ; the last colours again. IY: the strip, HL: its place in the table, DE:
    ; where its colours go
gs_colors:
    xor a, a
    ld (_colors), a
    ld (_iRunLines), a
    ld iy, #_strips
    ld a, S_CUT (iy)
    or a, a
    ret z                               ; none, and so none below
    ld hl, (_iFirst)
    call gs_extra
    ld a, (hl)
    inc hl
    ld S_CUT (iy), #1
    ld S_CUT_LINES (iy), a
    ld c, a
    add a, a
    add a, a
    ld e, a
    add a, c
    ld (_colors), a
    ld c, e
    ld b, #0
    ld de, #_colors + 1
    ldir
1$: inc iy
    ld a, S_LINE (iy)
    cp a, #SCREEN_LINES
    jp z, gs_bind
    call gs_extra
    ld a, S_CUT (iy)
    or a, a
    jr z, 1$
    push iy                             ; the next with colours, or the bottom
    pop ix
2$: inc ix
    ld a, S_LINE (ix)
    cp a, #SCREEN_LINES
    jr z, 3$
    ld a, S_CUT (ix)
    or a, a
    jr z, 2$
3$: ld b, (hl)                          ; B: its lines
    inc hl
    ld a, S_LINE (ix)
    sub a, S_LINE (iy)
    sub a, b
    ld c, a                             ; C: those from its last to the next
    ld a, #GSL_STRIPS_BAD_COLORS
    ret c                               ; the next, or the bottom, comes before
    ld a, S_LINE (ix)
    cp a, #SCREEN_LINES
    jr z, 4$
    ld a, c
    cp a, #2
    ld a, #1
    jr c, 5$
4$: xor a, a
    ld c, a
5$: ld (_iJoins), a
    ld a, b
    add a, c
    ld S_CUT_LINES (iy), a
    push bc
    ld c, a
    add a, a
    add a, a
    add a, c
    inc a
    ld c, a                             ; the bytes they take, and the run
    ld a, e
    sub a, #<_colors
    inc a
    ld S_CUT (iy), a
    dec a
    add a, c
    pop bc
    jr c, 99$
    cp a, #(GSL_STRIPS_COLORS_ROOM + 1)
    jr c, 6$
99$: ld a, #GSL_STRIPS_TOO_MANY
    ret
6$: ld a, (_iRunLines)
    or a, a
    jr nz, 7$
    ld (_iRun), de                      ; it starts a run
    ld (_iRunAt), iy
    ld a, (hl)
    and a, #RUN_TWO
    ld S_RUN (iy), a
7$: ld a, (_iRunLines)
    add a, S_CUT_LINES (iy)
    ld (_iRunLines), a
    ld a, S_LINE (iy)
    ld (_iLine), a
    push iy
    pop ix                              ; IX: the strip of the line before
8$: call gs_lead
    push bc
    ld a, (hl)
    and a, #0x1F
    ld (de), a
    inc hl
    inc de
    ld bc, #3
    ldir
    pop bc
    djnz 8$
    inc c
    jr 10$
9$: call gs_lead                        ; the last again, till the next
    push hl
    push bc
    ld hl, #-5
    add hl, de
    ld bc, #4
    ldir
    pop bc
    pop hl
10$: dec c
    jr nz, 9$
    ld a, (_iJoins)
    or a, a
    jp nz, 1$
    call gs_lead                        ; the end of the run: the line after
    push hl
    ld hl, (_iRun)
    ld ix, (_iRunAt)
    ld a, (_iRunLines)
    ld c, a
    or a, S_RUN (ix)
    ld S_RUN (ix), a
    ld a, c
    add a, a
    add a, a
    inc a
    ld (hl), a
    xor a, a
    ld (_iRunLines), a
    pop hl
    jp 1$

    ; the byte before a line of a run: 1 if the scroll changes on it. IX: the
    ; strip of the line above. The line past the bottom goes by the last strip,
    ; which may move up: there, a scroll no line shows
gs_lead:
    ld a, (_iLine)
    cp a, #SCREEN_LINES
    jr z, 1$
    cp a, S_LINE + 1 (ix)
    jr nz, 1$
    inc ix
1$: sub a, S_LINE (ix)
    jr z, 3$                            ; the first of a strip
    push bc
    ld b, a
    ld a, S_STEP (ix)
    or a, a
    jr z, 2$                            ; one value, on its first
    dec a
    and a, b                            ; every line, or every 2
    xor a, #1
2$: pop bc
    jr 4$
3$: inc a
4$: ld (de), a
    inc de
    ld a, (_iLine)
    inc a
    ld (_iLine), a
    ret

    ; the strips that start on a line a run writes the scroll of, marked: they
    ; stay where they are from it. A: 0, the answer
gs_bind:
    ld iy, #_strips
    ld c, #1                            ; C: the first line past the last run
1$: inc iy
    ld a, S_LINE (iy)
    cp a, #SCREEN_LINES
    jr z, 3$
    cp a, c
    jr nc, 2$
    set 6, S_RUN (iy)                   ; RUN_BOUND
2$: ld a, S_RUN (iy)
    and a, #RUN_LINES
    jr z, 1$
    add a, S_LINE (iy)
    inc a
    ld c, a
    jr 1$
3$: xor a, a
    ret

    ; ---- the chain, laid out in segBack: A 0 ---------------------------------
    ; Strip by strip: an interrupt a value, on the line before, those the
    ; run before writes left out (gs_burst); then, if the next starts a run,
    ; its sync and its own, or that of a pair. The sync writes a value on the
    ; line before a cut. gs_lay, A a strip: from it on, or from one above it, if
    ; how far the chain was before is known, and keeping that for A; gs_layAll:
    ; all of it
gs_layAll:
    ld a, #0xFF
    ld (_laidStrip), a
    ld a, #GSL_STRIPS_MAX               ; the record past the last: never
gs_lay:
    ld c, a
    ld a, (_laidStrip)
    ld e, a
    ld a, c
    add a, #<_strips
    ld (_lMark), a
    ld a, c
    cp a, e
    jr c, 0$
    jr nz, 12$
    ld a, #<(_strips + GSL_STRIPS_MAX)  ; kept already
    ld (_lMark), a
12$: ld iy, #_strips
    ld d, #0
    add iy, de
    ld hl, #_laidTo
    ld de, #_lay
    ld bc, #LAY
    ldir
    ld a, (_laidAt)
    ld c, a                             ; B is 0
    ld ix, (_segBack)
    ld a, (_laid)
    or a, a
    jr nz, 13$                          ; what is laid out before it is in the
    ld hl, (_segShown)                  ; table on show, or in this one, if a move
    ld de, (_segBack)                   ; since the last VBlank
    push bc
    ldir
    pop bc
13$: add ix, bc
    jr 1$
0$: ld ix, (_segBack)
    inc ix                              ; the count of the VBlank, the interrupts
    inc ix                              ; to the first that sets one
    ld hl, #_lay
    ld b, #LAY
    xor a, a
14$: ld (hl), a
    inc hl
    djnz 14$
    ld hl, #(I_NONE * 257)
    ld (L_WHAT), hl
    inc a
    ld (L_FREE), a                      ; line 0 is for the VBlank
    ld iy, #_strips
1$: .db 0xFD, 0x7D                      ; ld a, iyl
    ld hl, #_lMark
    cp a, (hl)
    call z, gs_keep
    ld c, S_LINE (iy)                   ; C: the line of its first value
    ld e, S_STEP (iy)                   ; E: the lines from one to the next
    ld a, (L_FREE)
    sub a, c
    jr c, 3$
    jr z, 3$
    ld b, a                             ; on lines of a run: on past it
    ld a, e
    or a, a
    jr z, 8$
    dec a
    jr z, 2$
    inc b
    res 0, b
2$: ld a, c
    add a, b
    ld c, a
3$: ld a, S_LINE + 1 (iy)
    sub a, c
    jr z, 8$
    jr c, 8$
    ld d, a                             ; D: the values. L: one on its last line
    ld l, #1
    ld a, e
    or a, a
    jr z, 4$
    dec a
    jr z, 5$                            ; one a line
    ld a, d                             ; one every 2
    inc a
    srl a
    ld d, a
    jr nc, 5$
    dec l
    jr 5$
4$: ld a, d                             ; one
    ld d, #1
    dec a
    jr z, 5$
    dec l
5$: ld a, S_RUN + 1 (iy)
    and a, #RUN_LINES
    jr z, 6$
    ld a, l
    ld (_lSync), a
    ld a, d
    sub a, l
    ld d, a
6$: call gs_burst
    jr 81$
8$: xor a, a
    ld (_lSync), a
81$: inc iy
    ld a, S_RUN (iy)
    and a, #RUN_LINES
    jr z, 10$
    add a, S_LINE (iy)                  ; a run: it writes the scroll of the line
    inc a                               ; after its last too
    ld (L_FREE), a
    ld a, S_RUN (iy)
    cp a, #(RUN_TWO | 1)
    jr nz, 9$
    ld a, (_lSync)                      ; one line of two colours: by itself, if
    or a, a                             ; no other interrupt comes on the lines
    jr nz, 9$                           ; beside its own
    ld a, S_STEP (iy)
    dec a
    jr z, 9$
    ld a, S_LINE + 1 (iy)
    sub a, S_LINE (iy)
    dec a
    jr z, 9$
    ld b, S_LINE (iy)
    dec b
    ld c, #I_PAIR
    jr 91$
9$: ld a, (_lSync)
    add a, #I_SYNC
    ld c, a
    ld b, S_LINE (iy)
    dec b
    dec b
    call gs_put
    ld b, S_LINE (iy)
    dec b
    ld c, #I_RUN
91$: call gs_put
10$: ld a, S_LINE (iy)
    cp a, #SCREEN_LINES
    jp nz, 1$
    ld a, (L_FIRST)
    or a, a
    jr z, 11$                           ; none: the screen never changes
    dec a
    call z, gs_middle
    ld b, #255                          ; the counts of the last two: never out
    ld hl, (L_WHAT)
    push hl
    ld a, l
    ld e, h
    call gs_count
    pop hl
    ld b, #255
    ld a, h
    ld e, #I_END
    call gs_count
    ld a, (_lValues)                    ; the values: all but that of line 0,
    dec a                               ; and the dummies
    ld hl, #L_LEADING
    add a, (hl)
    ld hl, #L_MIDDLE
    add a, (hl)
11$: ld (_irqs), a
    ld a, #1
    ld (_laid), a
    xor a, a
    ret

    ; how far the chain is before strip IY, kept
gs_keep:
    sub a, #<_strips
    ld (_laidStrip), a
    ld hl, #_lay
    ld de, #_laidTo
    ld bc, #LAY
    ldir
    ld a, (_segBack)
    ld c, a
    .db 0xDD, 0x7D                      ; ld a, ixl
    sub a, c
    ld (_laidAt), a
    ret

    ; D interrupts E lines apart, the first the line before C: each put by
    ; itself till the count between them is set, and the rest come at it
gs_burst:
    ld a, d
    or a, a
    ret z
    ld b, c
    dec b
    ld c, #I_LINE
    dec d
    jr z, gs_put
    push bc
    push de
    call gs_put
    pop de
    pop bc
1$: ld a, b
    add a, e
    ld b, a
    push bc
    push de
    call gs_put
    pop de
    pop bc
    dec d
    ret z
    ld a, (L_REG)
    inc a
    cp a, e
    jr nz, 1$
    ld hl, #L_SINCE
    ld a, (hl)
    add a, d
    ld (hl), a
    ld a, d
    dec e
    jr z, 2$
    add a, a
2$: ld hl, #L_LAST
    add a, (hl)
    ld (hl), a
    ret

    ; an interrupt: B its line, C what it is. Before the first, the dummies that
    ; set the chain up: the count of the VBlank, R, runs out on lines R and
    ; 2R + 1
gs_put:
    ld a, (L_FIRST)
    sub a, #2
    jp z, gs_put1
    inc a
    jr z, 3$
    ld a, #2                            ; the first
    ld (L_FIRST), a
    push bc
    ld a, b
    sub a, #2
    jr c, 1$
    ld hl, #L_LEADING                    ; from line 2 on: two dummies, R = (its
    ld (hl), #2                         ; line - 3) / 2: from line 3 none on the
    jr z, 11$                           ; line before it, where a pair would come
    dec a                               ; late
11$: srl a
    ld (L_REG), a
    ld -2 (ix), a
    ld b, a
    ld c, #I_LINE
    push af
    call gs_put1
    pop af
    add a, a
    inc a
    ld b, a
    ld c, #I_LINE
    call gs_put1
    pop bc
    jr gs_put1
1$: xor a, a                            ; on line 0 or 1: R = 0
    ld (L_REG), a
    ld -2 (ix), a
    ld a, b
    or a, a
    jr z, 2$
    ld a, #1                            ; on line 1: a dummy on line 0
    ld (L_LEADING), a
    ld bc, #I_LINE
    call gs_put1
    pop bc
    jr gs_put1
2$: ld a, #1                            ; on line 0: the next on line 1
    ld (L_FIRST), a
    pop bc
    jr gs_put1
3$: ld a, #2                            ; or a dummy there
    ld (L_FIRST), a
    ld a, b
    dec a
    jr z, gs_put1
    push bc
    call gs_middle
    pop bc

    ; an interrupt on line B, C what it is: the lines from the last to it are
    ; the count of the last but one
gs_put1:
    ld hl, #L_LAST
    ld a, b
    sub a, (hl)
    dec a
    ld (hl), b
    ld b, a
    ld hl, #L_WHAT
    ld a, (hl)
    inc hl
    ld e, (hl)
    ld (hl), c
    dec hl
    ld (hl), e

    ; the count of an interrupt, B, in the table: A what it is, E the next
gs_count:
    cp a, #I_NONE
    ret z
    or a, a
    jr nz, 2$
    ld hl, #L_SINCE
    inc (hl)
    ld a, e
    dec a
    cp a, #I_END
    jr c, 1$                            ; before a cut, or the last: always
    ld a, (L_REG)
    cp a, b
    ret z                               ; the one there already
1$: ld a, (L_SINCE)
    ld -1 (ix), a
    jr 3$
2$: cp a, #I_PAIR
    jr nc, 3$
    ld 0 (ix), b                        ; a sync: that of its run comes after it
    inc ix
    ld a, b
    ld (L_REG), a
    ret
3$: ld 0 (ix), b
    inc ix
    ld a, b
    ld (L_REG), a
    xor a, a
    ld (L_SINCE), a
    inc ix                              ; the interrupts to the next that sets one
    ld a, e
    dec a
    cp a, #I_END
    ret nc
    ld -1 (ix), #0                      ; none: the handler of the next
    add a, a
    ld e, a
    ld d, #0
    ld hl, #gs_handlers
    add hl, de
    ld a, (hl)
    ld 0 (ix), a
    inc hl
    ld a, (hl)
    ld 1 (ix), a
    inc ix
    inc ix
    ret

    ; a dummy on line 1, after one on line 0
gs_middle:
    ld a, #1
    ld (L_MIDDLE), a
    ld b, a
    ld c, #I_LINE
    jr gs_put1

gs_handlers:
    .dw _gs_hSync, _gs_hSyncValue, _gs_hPair, _GSL_stripsIdle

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
