/* **************************************************
   GSXLib strips - raster parallax over a GSXLib map
   (see GSXStrips.h and PARALLAX.md)

   How it works. A strip's scroll is written from the
   line interrupt, and written from there it shows from
   the line after next (PARALLAX.md section 4): the line
   counter runs out LEAD_LINES ahead of each strip but
   the top one. The counter (VDP register 10) reloads
   from the register when it runs out, with what the
   register holds then, so each interrupt can only set
   the count to the one after next: the VBlank writes
   the top strip's scroll and starts a short count,
   which runs out twice before the first strip below it
   (those two write the top strip's scroll again), and
   those set the counts the rest come by. The last two
   set 255, which never runs out in a frame.

   Each strip's position, in 8.8 px, is the window's x
   times its factor plus its drift, added up frame after
   frame; its scroll is minus its high byte. A strip's
   rows repeat every 256 px (PARALLAX.md section 3), so
   16 bits keep all there is of it. To take no product
   while the window moves, the step each strip makes for
   each move of -8..+8 px is worked out once, at init.
   GSL_stripsUpdate works a frame's scrolls out into a
   table of their own, and the VBlank hands it to the
   interrupt: one table is on the screen while the next
   frame's is filled.
   ************************************************** */

#include "SMSlib.h"
#include "GSXStrips.h"

#define SCREEN_ROWS     24      /* tile rows of the 192-line screen */
#define LEAD_LINES      2       /* a scroll written from the handler shows from
                                   the line after next of the one the counter
                                   ran out on (measured in Emulicious with the
                                   handler below, timed as examples/gsxlib_parallax's) */
#define FIRST_COUNT_MAX 3       /* the VBlank's count: out by line 3 at the latest */
#define STEP_MOST       8       /* px the window moves a frame at the most */
#define STEPS           (2 * STEP_MOST + 1)
#define IRQS_MAX        (GSL_STRIPS_MAX + 1)

static unsigned char stripCount;            /* 0: nothing to run */
static unsigned char drifting;              /* a strip has a drift */
/* each strip's factor (8.8, of the window's x), then each one's drift (8.8 px
   a frame): one array, so that a pointer to a factor is one to its drift too,
   GSL_STRIPS_MAX on */
static int motion[2 * GSL_STRIPS_MAX];
#define factor  motion
#define drift   (motion + GSL_STRIPS_MAX)
static unsigned int stripAt[GSL_STRIPS_MAX];
static unsigned int step[GSL_STRIPS_MAX * STEPS];   /* [strip][move + STEP_MOST] */
static unsigned int stripsX;                /* the x the strips are at */
static unsigned char stale;                 /* tables behind the strips' latest */
static unsigned char countStart;            /* the count the VBlank starts */

/* The line interrupts' table for a frame: for each interrupt, the scroll it
   writes and the count it sets. The first two write the top strip's, and each
   strip below has its own from then on. */
static unsigned char irqTable[2][2 * IRQS_MAX];
static unsigned char *filling;
static unsigned char *showing;
static unsigned char filled;                /* filling has the next frame in it */
static unsigned char armed;                 /* the line interrupt is on */
static unsigned char *irqNext;              /* the interrupt's entry in showing */

static unsigned int jumpMoved;

/* the strips moved on for a jump of the window, moved px: at init, and when
   the window is placed somewhere else. A product each (SDCC's __mulint: HL
   times DE into DE), which the rest of the time the step table saves; 16 bits
   of it is all of it */
static void jumpStrips (unsigned int moved) __naked
{
  (void)moved;                          /* in HL */
  __asm
    ld (_jumpMoved), hl
    ld hl, #_stripAt
    ld a, (_stripCount)
    ld b, a
1$: push bc
    push hl                             ; the position of the strip
    ld bc, #(_motion - _stripAt)
    add hl, bc
    ld e, (hl)                          ; its factor
    inc hl
    ld d, (hl)
    ld hl, (_jumpMoved)
    call __mulint                       ; the move times the factor
    pop hl
    push hl
    ld bc, #(_motion + 2 * GSL_STRIPS_MAX - _stripAt)
    add hl, bc
    ld a, (hl)                          ; plus its drift
    inc hl
    ld h, (hl)
    ld l, a
    add hl, de
    ex de, hl
    pop hl
    ld a, (hl)                          ; onto the position
    add a, e
    ld (hl), a
    inc hl
    ld a, (hl)
    adc a, d
    ld (hl), a
    inc hl
    pop bc
    djnz 1$
    ret
  __endasm;
}

/* the strips moved on for a move of the window: s points at the first strip's
   step for it, the next strip's being a row of STEPS on */
static void stepStrips (const unsigned int *s) __naked
{
  (void)s;                              /* in HL */
  __asm
    ex de, hl
    ld hl, #_stripAt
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
    inc hl
    ld a, e                             ; a row on, less the byte read
    add a, #(2 * STEPS - 1)
    ld e, a
    jr nc, 2$
    inc d
2$: djnz 1$
    ret
  __endasm;
}

/* the strips' scrolls into the table being filled: minus each one's high
   byte. The first two interrupts write the top strip's, so it has two */
static void fillTable (void)
{
  const unsigned char *at = (const unsigned char *)stripAt + 1;
  unsigned char *entry = filling + 2;
  unsigned char n = stripCount;

  do {
    *entry = (unsigned char)(0 - *at);
    at += 2;
    entry += 2;
  } while (--n);
  filling[0] = filling[2];
  filled = 1;
}

/* The lines the counter runs out on: twice to set the chain up - at first,
   and at 2 x first + 1, as it reloads with the same count - then LEAD_LINES
   ahead of each strip below the top one. Each interrupt sets the count to the
   one after next: the first, to the first strip's line; each of the others,
   to the next strip's, 8 lines a row on (LEAD_LINES cancels out); the last
   two, 255. Interrupts have to come 2 lines apart at least, SMSlib's ISR
   taking more than one: with strips a whole tile row tall, and the first
   count no more than (line - 3) / 2, they always do. */
/* In assembly: init only, but in the fixed banks, and SDCC made 700 bytes of
   the C. What it does, in C:

     n = table[0];                              1..GSL_STRIPS_MAX, or BAD_COUNT
     for each strip i: its row, mode and speed
       i == 0: row == 0; i > 0: last row < row < SCREEN_ROWS, or BAD_ROWS
       i == 1: first = row; i >= 2: count[i - 1] = (row - last) * 8 - 1
       mode 0: factor = speed, drift = 0; 1: 0, speed; 2: 0x100, speed;
       more: BAD_MODE. A drift: drifting = 1
     n == 1: done, nothing to run
     line = first * 8 - LEAD_LINES; first = min(FIRST_COUNT_MAX, (line - 3) / 2)
     count[0] = line - (2 * first + 1) - 1; count[n - 1] = count[n] = 255
     step[i][move + STEP_MOST] = move * factor[i] + drift[i], move -8..+8
     stripAt[] = 0, both tables' counts the same, the line interrupt's handler
     SMSlib's, a count of 255; stripCount = n; GSL_stripsUpdate(x)

   count[k] is the count interrupt k sets: irqTable[0][2k + 1]. */
static unsigned char initCount;
static unsigned int *initAt;

unsigned char GSL_stripsInit (const void *table, unsigned int x) __naked
{
  (void)table;                          /* in HL */
  (void)x;                              /* in DE */
  __asm
    push de                             ; x, for the update at the end
    push hl
    ld a, (_armed)
    or a, a
    call nz, _GSL_stripsPause
    pop hl
    xor a, a
    ld (_stripCount), a                 ; nothing runs while this goes on
    ld (_drifting), a
    ld a, (hl)                          ; the strip count, 1..GSL_STRIPS_MAX
    inc hl
    ld (_initCount), a
    dec a
    cp a, #GSL_STRIPS_MAX
    ld a, #GSL_STRIPS_BAD_COUNT
    jr nc, 9$
    ld de, #_motion                     ; the first strip: row 0
    ld a, (hl)
    inc hl
    or a, a
    jr nz, 8$
    call 20$
    jr c, 7$
    ld a, (_initCount)
    dec a
    jr z, 6$                            ; the playfield alone: nothing to run
    ld b, a
    ld a, (hl)                          ; the second: below the first, on the screen
    inc hl
    or a, a
    jr z, 8$
    cp a, #SCREEN_ROWS
    jr nc, 8$
    ld c, a                             ; the last row
    ld (_countStart), a                 ; its row, for now
    call 20$
    jr c, 7$
    push hl
    ld hl, #(_irqTable + 3)             ; the count interrupt 1 sets
    ld (_initAt), hl
    pop hl
    dec b
    jr z, 2$
1$: ld a, (hl)                          ; the others: each below the last
    inc hl
    cp a, c
    jr z, 8$
    jr c, 8$
    cp a, #SCREEN_ROWS
    jr nc, 8$
    push hl
    ld l, a
    sub a, c                            ; 8 lines a row on, less one
    add a, a
    add a, a
    add a, a
    dec a
    ld c, l
    ld hl, (_initAt)
    ld (hl), a
    inc hl
    inc hl
    ld (_initAt), hl
    pop hl
    call 20$
    jr c, 7$
    djnz 1$
    jr 2$

6$: xor a, a                            ; GSL_STRIPS_OK
    jr 9$
7$: ld a, #GSL_STRIPS_BAD_MODE
    jr 9$
8$: ld a, #GSL_STRIPS_BAD_ROWS
9$: pop de
    ret

2$: ld a, (_countStart)                 ; the first strip line, and the first count
    add a, a
    add a, a
    add a, a
    sub a, #LEAD_LINES
    ld c, a
    sub a, #3
    srl a
    cp a, #(FIRST_COUNT_MAX + 1)
    jr c, 3$
    ld a, #FIRST_COUNT_MAX
3$: ld (_countStart), a
    add a, a                            ; the count interrupt 0 sets
    inc a
    inc a
    ld b, a
    ld a, c
    sub a, b
    ld (_irqTable + 1), a
    ld a, (_initCount)                  ; the last two, 255
    ld l, a
    ld h, #0
    add hl, hl
    ld de, #(_irqTable - 1)
    add hl, de
    ld (hl), #255
    inc hl
    inc hl
    ld (hl), #255
    ld hl, #_irqTable                   ; the other table the same
    ld de, #(_irqTable + 2 * IRQS_MAX)
    ld bc, #(2 * IRQS_MAX)
    ldir

    ld hl, #_step                       ; each strip a row of steps
    ld (_initAt), hl
    ld hl, #_motion
    ld a, (_initCount)
4$: push af
    ld c, (hl)                          ; the factor
    inc hl
    ld b, (hl)
    inc hl
    push hl
    ld de, #(2 * GSL_STRIPS_MAX - 2)
    add hl, de
    ld e, (hl)                          ; the drift
    inc hl
    ld d, (hl)
    ld h, b
    ld l, c
    add hl, hl
    add hl, hl
    add hl, hl
    ex de, hl
    or a, a
    sbc hl, de                          ; a move of -8: the drift less 8 factors
    ex de, hl
    ld hl, (_initAt)
    ld a, #STEPS
5$: ld (hl), e
    inc hl
    ld (hl), d
    inc hl
    ex de, hl
    add hl, bc                          ; a factor more each px
    ex de, hl
    dec a
    jr nz, 5$
    ld (_initAt), hl
    pop hl
    pop af
    dec a
    jr nz, 4$

    ld hl, #_stripAt
    ld b, #(2 * GSL_STRIPS_MAX)
    xor a, a
10$: ld (hl), a
    inc hl
    djnz 10$
    ld (_filled), a
    ld (_stripsX), a
    ld (_stripsX + 1), a
    ld a, #2                            ; both tables filled to start with
    ld (_stale), a
    ld hl, #_irqTable
    ld (_filling), hl
    ld hl, #(_irqTable + 2 * IRQS_MAX)
    ld (_showing), hl
    ld hl, #_GSL_stripsLineHandler      ; off till the first VBlank starts it,
    call _SMS_setLineInterruptHandler   ; with a count too long to run out
    ld l, #255
    call _SMS_setLineCounter
    ld a, (_initCount)
    ld (_stripCount), a
    pop hl                              ; x
    call _GSL_stripsUpdate
    xor a, a                            ; GSL_STRIPS_OK
    ret

    ; a strip: HL at its mode, then its speed; DE at its factor, its drift
    ; 2 * GSL_STRIPS_MAX bytes on. On to the next of both, carry set for a
    ; mode that is not 0, 1 or 2. Keeps BC
20$: ld a, (hl)
    inc hl
    cp a, #3
    ccf
    ret c
    push bc
    ld c, (hl)                          ; the speed
    inc hl
    ld b, (hl)
    inc hl
    push hl
    ld hl, #(2 * GSL_STRIPS_MAX)
    add hl, de
    or a, a
    jr nz, 21$
    ld (hl), a                          ; 0 with the window: no drift,
    inc hl
    ld (hl), a
    ex de, hl
    ld (hl), c                          ; the speed its factor
    inc hl
    ld (hl), b
    jr 22$
21$: ld (hl), c                          ; 1 and 2 on their own: the speed their drift,
    inc hl
    ld (hl), b
    dec a                               ; and a factor of 0, or 1 over the stage
    ex de, hl
    ld (hl), #0
    inc hl
    ld (hl), a
    ld a, c
    or a, b
    jr z, 22$
    ld a, #1
    ld (_drifting), a
22$: inc hl
    ex de, hl
    pop hl
    pop bc
    or a, a                             ; no carry
    ret
  __endasm;
}

void GSL_stripsUpdate (unsigned int x)
{
  unsigned int moved;

  if (!stripCount) return;
  moved = x - stripsX;
  stripsX = x;
  if (!drifting) {
    /* with the window still nothing moves: once both tables have the strips'
       latest, there is nothing to do */
    if (moved) stale = 2;
    else if (!stale) return;
    stale--;
  }
  /* anything over STEP_MOST px is a jump. Strips that drift move on every
     frame, the window still or not; with none, a still window moves nothing */
  if (moved + STEP_MOST > 2 * STEP_MOST)
    jumpStrips(moved);
  else if (moved || drifting)
    stepStrips(step + (unsigned char)(moved + STEP_MOST));
  fillTable();
}

void GSL_stripsVBlank (void)
{
  unsigned char *t;

  if (!stripCount) return;
  if (filled) {
    t = showing;
    showing = filling;
    filling = t;
    filled = 0;
  }
  irqNext = showing;
  /* the top strip's scroll, and the count to the first interrupt. With
     interrupts off all the same: on a frame that ran late this is no longer
     the VBlank, and an interrupt between the two halves of a register's
     write would take the rest of it for something else */
  __asm__("di");
  SMS_VDPControlPort = showing[0];
  SMS_VDPControlPort = 0x88;
  SMS_VDPControlPort = countStart;
  SMS_VDPControlPort = 0x8A;
  __asm__("ei");
  if (!armed) {
    armed = 1;
    SMS_enableLineInterrupt();
  }
}

void GSL_stripsPause (void)
{
  SMS_disableLineInterrupt();
  armed = 0;
}

/* SMSlib's ISR calls it with every register saved but IX, and interrupts off:
   they stay off, which is why the registers are written here and not with
   SMSlib's calls, which turn them back on. The count goes first - it only has
   to be in before the next interrupt. The scroll is written 144 cycles in, a
   cycle ahead of examples/gsxlib_parallax's handler: LEAD_LINES was measured
   with that one */
void GSL_stripsLineHandler (void) __naked
{
  __asm
    ld hl, (_irqNext)
    ld b, (hl)                  ; the scroll
    inc hl
    ld a, (hl)                  ; the count
    inc hl
    ld (_irqNext), hl
    out (0xBF), a               ; the VDP control port
    ld a, #0x8A                 ; register 10, the line counter
    out (0xBF), a
    nop                         ; 24 cycles: the scroll goes where the
    nop                         ; example handler puts it
    nop
    nop
    nop
    nop
    ld a, b
    out (0xBF), a
    ld a, #0x88                 ; register 8, the horizontal scroll
    out (0xBF), a
    ret
  __endasm;
}

/* The strips own ISR, for crt0_strips.rel, whose IRQ vector jumps here. The
   line interrupt is taken here, the scroll written at the very cycle SMSlib's
   ISR and the handler above write it - 301 after the Z80 starts taking the
   interrupt, so LEAD_LINES holds - but without the registers SMSlib's saves
   round the call: 44 cycles less an interrupt. Anything else - the VBlank's,
   or any with the strips paused - goes on to SMS_isr as it came, which costs
   the VBlank's 61 cycles more.
   The two are told apart by the V counter, which can be read without
   touching the VDP's flags: line interrupts come on the picture's lines, the
   strips' last by line 182, and the VBlank's from line 192 on. That only goes
   wrong if the VBlank's is held off - interrupts disabled - past the end of
   the blank while the strips run: pause them before anything that long. */
void GSL_stripsISR (void) __naked
{
  __asm
    push af                     ; 34 cycles in: 13 to take it, 10 to jump here
    in a, (0x7E)                ; the V counter
    cp a, #0xC0
    jr nc, 9$                   ; the VBlank: SMSlib
    ld a, (_armed)
    or a, a
    jr z, 9$                    ; the strips paused: SMSlib
    push hl
    in a, (0xBF)                ; takes the interrupt off, as SMSlib would
    ld (_SMS_VDPFlags), a       ; and keeps the flags as it does
    ld hl, (_irqNext)
    inc hl
    ld a, (hl)                  ; the count
    out (0xBF), a
    ld a, #0x8A                 ; register 10, the line counter
    out (0xBF), a
    inc hl
    ld (_irqNext), hl
    dec hl
    dec hl
    ex (sp), hl                 ; 55 cycles to wait, 210 to 265 in
    ex (sp), hl
    ld a, (_irqNext)
    nop
    ld a, (hl)                  ; the scroll
    out (0xBF), a
    ld a, #0x88                 ; register 8, the horizontal scroll
    out (0xBF), a               ; 301 cycles in
    pop hl
    pop af
    ei
    reti
9$: pop af
    jp _SMS_isr
  __endasm;
}
