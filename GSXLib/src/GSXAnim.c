/* **************************************************
   GSXLib animation - tile and palette animations
   (see GSXAnim.h and ANIMATION.md)

   How it works. Each animation keeps its place in its
   turn: a state (still, in its delay, or running), the
   step it is on, how many steps of the turn are left
   after it, and the frame it shows. Its ticks left are
   in cTimers, and a single countdown runs to the soonest
   of them: a frame where nothing changes costs the same
   with one animation or twenty. When the countdown runs
   out, every counting animation is moved on by the
   ticks it ran, and the ones that run out step on.

   A tile animation's frame is its tiles' patterns one
   after another, and each step says which of its tiles
   change from the step before, in runs of tiles side by
   side in VRAM: a step lists those runs (all its tiles,
   if some still wait from before: they may hold
   anything) in a stretch of its own of rList, 5 bytes a
   run - its VRAM address, its patterns, its tiles - and
   joins the queue of the ones waiting. The VBlank only
   writes: a run's address once, then 32 bytes a tile.

   The VBlank writes the palette animations due, then the
   queue, the oldest first: each animation's tiles whole
   if they fit in what is left of the budget, counting
   one more for the animation itself (its place in the
   queue and its first run take about a tile's time);
   the first in line, alone over the budget, what fits;
   the rest wait for the next VBlank.

   init and launch are C (they run once); the rest is
   assembly. examples/gsxlib_anim_test is the ROM it is
   checked with, against its check/model.py.
   ************************************************** */

#include <stddef.h>
#include "GSXAnim.h"

#define ANIMS_MAX   (GSL_ANIM_TILE_MAX + GSL_ANIM_PALETTE_MAX)
#define RUN_ENTRY   5           /* a run waiting: VRAM address, patterns, tiles */
#define VDP_DATA    0xBE
#define VDP_CONTROL 0xBF

#define STILL       0           /* its frame stays */
#define DELAY       1           /* counting its delay down */
#define RUN         2           /* counting its step down */

#define F_ONCE      0x01        /* its turn is made once */
#define F_STILLNOW  0x02        /* (stepOn's: it stops on this step) */
#define F_QUEUED    0x40        /* in the queue of the tile animations waiting */
#define F_TILE      0x80        /* a tile animation */

typedef struct {
  unsigned char state;
  unsigned char left;             /* the steps of its turn after this one */
  unsigned char flags;
  const unsigned char *step;      /* its step: duration, frame (, runs) */
  const unsigned char *entry;     /* the animation, in the table */
  unsigned char due;              /* its tiles waiting; a palette one, 1: its colours */
  const unsigned char *frame;     /* the frame it shows */
  union {
    struct {
      unsigned char *next;        /* its first run waiting, in its stretch of rList */
      unsigned char *list;        /* its stretch of rList */
      unsigned int *addr;         /* its tiles' VRAM addresses, in tAddr */
    } t;                          /* a tile animation */
    struct {
      unsigned char runs;         /* its runs of entries */
      const unsigned char *run;   /* the runs, in the table */
    } p;                          /* a palette animation */
  } u;
} Anim;

/* the assembly's offsets into an Anim */
#define A_STATE     0
#define A_LEFT      1
#define A_FLAGS     2
#define A_STEP      3
#define A_ENTRY     5
#define A_DUE       7
#define A_FRAME     8
#define A_NEXT      10
#define A_LIST      12
#define A_ADDR      14
#define A_RUNS      10
#define A_RUN       11
#define ANIM        16          /* x 16: four add hl,hl */

typedef char anim_layout[(sizeof(Anim) == ANIM && offsetof(Anim, left) == A_LEFT && offsetof(Anim, flags) == A_FLAGS &&
                          offsetof(Anim, step) == A_STEP && offsetof(Anim, entry) == A_ENTRY &&
                          offsetof(Anim, due) == A_DUE && offsetof(Anim, frame) == A_FRAME &&
                          offsetof(Anim, u.t.next) == A_NEXT && offsetof(Anim, u.t.list) == A_LIST &&
                          offsetof(Anim, u.t.addr) == A_ADDR && offsetof(Anim, u.p.runs) == A_RUNS &&
                          offsetof(Anim, u.p.run) == A_RUN) ? 1 : -1];

static const unsigned char *aTable;
static unsigned int aBase;                  /* the tileset's first tile in VRAM: a write's address */
static unsigned char aCount;                /* the animations playing: 0, none */
static Anim anims[ANIMS_MAX];
static unsigned int tAddr[GSL_ANIM_TILES_MAX];              /* each tile's VRAM address, a write */
static unsigned char rList[GSL_ANIM_TILES_MAX * RUN_ENTRY]; /* the runs waiting */

/* the ticks: each animation's left (0: not counting), behind by what the
   countdown has run of its span */
static unsigned char cTimers[ANIMS_MAX];
static unsigned char aSpan, aCountdown;

/* the writes waiting */
static unsigned char aPending;              /* anything to write */
static unsigned char aWaiting;              /* the tiles waiting */
static Anim *tQueue[GSL_ANIM_TILE_MAX];     /* the tile animations waiting, the oldest first: a ring */
static unsigned char tHead, tCount;
static Anim *pQueue[GSL_ANIM_PALETTE_MAX];  /* the palette animations whose colours are due */
static unsigned char pCount;

/* the VBlank's working values */
static unsigned char vLeft, vWrote, vToWrite, vRuns;

/* in the assembly below; not static, so that C's calls keep them */
void GSLa_list (Anim *a, const unsigned char *runs);

static const unsigned char *at (unsigned int offset)
{
  return aTable + offset;
}

static unsigned int word (const unsigned char *p)
{
  return p[0] | (p[1] << 8);
}

/* the first step: after a tile animation's places and its all-runs offset,
   after a palette one's runs */
static const unsigned char *stepsOf (const unsigned char *e, unsigned char tile)
{
  return tile ? e + 6 + 2 * e[2] : e + 5 + 2 * e[4];
}

/* the counting animations on to now: they are behind by what the countdown
   has run of its span */
static void settle (void)
{
  unsigned char gone = aSpan - aCountdown, i;
  for (i = 0; i < aCount; i++)
    if (cTimers[i])
      cTimers[i] -= gone;
  aSpan = aCountdown;
}

/* the countdown to the soonest step */
static void rearm (void)
{
  unsigned char soonest = 0xFF, i;
  for (i = 0; i < aCount; i++)
    if (cTimers[i] && cTimers[i] < soonest)
      soonest = cTimers[i];
  aSpan = aCountdown = soonest;
}

static void colours (Anim *a)
{
  if (!a->due) {
    a->due = 1;
    pQueue[pCount++] = a;
    aPending = 1;
  }
}

/* an animation at tick 0: its first step's frame, waiting or counting. What
   changes is listed: the first step's runs if it was on its last step, all
   its tiles otherwise */
static void restart (Anim *a, unsigned char number, unsigned char wait)
{
  const unsigned char *e = a->entry;
  const unsigned char *s = stepsOf(e, a->flags & F_TILE);
  const unsigned char *f = at(word(s + 1));
  unsigned char wasLast = !a->left;

  a->step = s;
  a->left = e[3] - 1;
  if (wait || e[3] == 1) {
    a->state = STILL;
    cTimers[number] = 0;
  } else if (e[1]) {
    a->state = DELAY;
    cTimers[number] = e[1];
  } else {
    a->state = RUN;
    cTimers[number] = s[0];
  }
  if (f != a->frame) {
    a->frame = f;
    if (a->flags & F_TILE)
      GSLa_list(a, at(word(wasLast ? s + 3 : e + 4 + 2 * e[2])));
    else
      colours(a);
  }
}

unsigned char GSL_animInit (const void *table, unsigned int firstTile)
{
  const unsigned char *t = table;
  const unsigned char *e, *s;
  unsigned char total, tiles, i, k, n, runs, sum, size, first;
  unsigned int count;
  Anim *a;

  aCount = 0;
  aPending = 0;
  aWaiting = 0;
  tHead = 0;
  tCount = 0;
  pCount = 0;
  aSpan = aCountdown = 0xFF;
  if (t[0] != GSL_ANIM_VERSION)
    return GSL_ANIM_BAD_VERSION;
  if (t[1] > GSL_ANIM_TILE_MAX || t[2] > GSL_ANIM_PALETTE_MAX)
    return GSL_ANIM_BAD_COUNT;
  aTable = t;
  aBase = (firstTile << 5) | 0x4000;
  tiles = t[1];
  total = tiles + t[2];

  /* every animation checked, before anything plays */
  count = 0;
  for (i = 0; i < total; i++) {
    e = t + word(t + 4 + 2 * i);
    n = e[2];
    if ((e[0] & ~(GSL_ANIM_ONCE | GSL_ANIM_BY_GAME | GSL_ANIM_SHOWN)) || !n || !e[3])
      return GSL_ANIM_BAD_ANIMATION;
    if (i < tiles) {
      if (n > GSL_ANIM_TILES_MAX)
        return GSL_ANIM_BAD_ANIMATION;
      count += n;
      size = 5;
    } else {
      runs = e[4];
      if (n > GSL_ANIM_ENTRIES_MAX || !runs || runs > n)
        return GSL_ANIM_BAD_ANIMATION;
      sum = 0;
      for (k = 0; k < runs; k++)
        sum += e[6 + 2 * k];
      if (sum != n)
        return GSL_ANIM_BAD_ANIMATION;
      size = 3;
    }
    s = stepsOf(e, i < tiles);
    for (k = e[3]; k; k--, s += size)
      if (!s[0])
        return GSL_ANIM_BAD_ANIMATION;
  }
  if (count > GSL_ANIM_TILES_MAX)
    return GSL_ANIM_TOO_MANY_TILES;

  /* each at its first frame, counting or waiting; what isn't there yet, listed */
  first = 0;
  for (i = 0, a = anims; i < total; i++, a++) {
    e = t + word(t + 4 + 2 * i);
    a->entry = e;
    a->due = 0;
    a->left = 0;
    if (i < tiles) {
      a->flags = (e[0] & GSL_ANIM_ONCE) | F_TILE;
      a->u.t.list = &rList[first * RUN_ENTRY];
      a->u.t.addr = &tAddr[first];
      for (k = 0; k < e[2]; k++)
        tAddr[first + k] = word(e + 4 + 2 * k) + aBase;
      first += e[2];
    } else {
      a->flags = e[0] & GSL_ANIM_ONCE;
      a->u.p.runs = e[4];
      a->u.p.run = e + 5;
    }
    s = stepsOf(e, i < tiles);
    a->frame = at(word(s + 1));             /* restart leaves it: nothing changes */
    restart(a, i, e[0] & GSL_ANIM_BY_GAME);
    if (!(e[0] & GSL_ANIM_SHOWN)) {
      if (i < tiles)
        GSLa_list(a, at(word(e + 4 + 2 * e[2])));
      else
        colours(a);
    }
  }
  aCount = total;
  rearm();
  return GSL_ANIM_OK;
}

void GSL_animLaunch (unsigned char animation)
{
  if (animation < aCount) {
    settle();
    restart(&anims[animation], animation, 0);
    rearm();
  }
}

/* list the runs a tile animation's frame change writes - or all its tiles,
   if some still wait from before (they may hold anything) - and put it in the
   queue, if it isn't. HL = the animation, DE = the runs (a count, then first
   and count pairs) */
void GSLa_list (Anim *a, const unsigned char *runs) __naked
{
  (void)a;
  (void)runs;
  __asm
    push ix
    push hl
    pop ix                              ; IX = the animation
    ld a, A_DUE (ix)
    or a, a
    jr z, 1$
    ld b, a                             ; some still wait: all its tiles
    ld a, (_aWaiting)
    sub a, b
    ld (_aWaiting), a
    ld l, A_ENTRY (ix)
    ld h, A_ENTRY + 1 (ix)
    inc hl
    inc hl
    ld e, (hl)                          ; its tiles
    ld d, #0
    inc hl
    inc hl
    add hl, de
    add hl, de                          ; past its places: its all-runs offset
    ld e, (hl)
    inc hl
    ld d, (hl)
    ld hl, (_aTable)
    add hl, de
    ex de, hl
1$: ld a, (de)                          ; the runs
    inc de
    ld A_DUE (ix), #0
    or a, a
    jr z, 9$                            ; none: nothing to write
    ld b, a
    ld l, A_LIST (ix)
    ld h, A_LIST + 1 (ix)
    ld A_NEXT (ix), l
    ld A_NEXT + 1 (ix), h
    ex de, hl                           ; HL = the runs, DE = the list
    ld c, #0                            ; the tiles listed
2$: push bc
    ld c, (hl)                          ; a run: its first tile
    inc hl
    ld a, (hl)                          ; its tiles
    inc hl
    push hl
    push af
    ld l, A_ADDR (ix)                   ; its VRAM address
    ld h, A_ADDR + 1 (ix)
    ld b, #0
    add hl, bc
    add hl, bc
    ld a, (hl)
    ld (de), a
    inc de
    inc hl
    ld a, (hl)
    ld (de), a
    inc de
    ld l, c                             ; its patterns: in the frame, from 32 x its first
    ld h, b
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    ld c, A_FRAME (ix)
    ld b, A_FRAME + 1 (ix)
    add hl, bc
    ex de, hl
    ld (hl), e
    inc hl
    ld (hl), d
    inc hl
    pop af
    ld (hl), a                          ; its tiles
    inc hl
    ex de, hl
    pop hl
    pop bc
    add a, c
    ld c, a
    djnz 2$
    ld A_DUE (ix), c
    ld a, (_aWaiting)
    add a, c
    ld (_aWaiting), a
    bit 6, A_FLAGS (ix)                 ; F_QUEUED: in the queue already
    jr nz, 9$
    set 6, A_FLAGS (ix)
    ld a, (_tHead)                      ; at its end
    ld hl, #_tCount
    add a, (hl)
    inc (hl)
    and a, #GSL_ANIM_TILE_MAX - 1
    add a, a
    ld e, a
    ld d, #0
    ld hl, #_tQueue
    add hl, de
    push ix
    pop de
    ld (hl), e
    inc hl
    ld (hl), d
    ld a, #1
    ld (_aPending), a
9$: pop ix
    ret
  __endasm;
}

/* an animation's delay or step ran out: its first step, or the next. HL = the
   animation. Returns A = the ticks of its new step, or 0: it stays still now */
void GSLa_stepOn (Anim *a) __naked
{
  (void)a;
  __asm
    ld a, (hl)                          ; its state
    cp a, #RUN
    jr z, 1$
    ld (hl), #RUN                       ; out of its delay: its first step
    inc hl
    inc hl
    inc hl
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a
    ld a, (hl)                          ; its duration
    ret
1$: inc hl                              ; -> left
    ld a, (hl)
    or a, a
    jp z, 6$                            ; the turn over
    dec a
    ld (hl), a
    ld b, a                             ; B = left from now
    inc hl                              ; -> flags
    ld c, (hl)                          ; C = flags
    inc hl                              ; -> step
    ld e, (hl)
    inc hl
    ld d, (hl)
    ld a, #3                            ; the next step: 3 bytes on, 5 for a tile one
    bit 7, c
    jr z, 2$
    ld a, #5
2$: add a, e
    ld e, a
    jr nc, 3$
    inc d
3$: ld (hl), d
    dec hl
    ld (hl), e                          ; HL -> step, DE = the step
20$: ld a, b                            ; one made once stays on its last step
    or a, a
    jr nz, 4$
    bit 0, c
    jr z, 4$
    dec hl
    dec hl
    dec hl
    ld (hl), #STILL
    inc hl
    inc hl
    inc hl
    set 1, c                            ; F_STILLNOW: it returns 0
4$: ld a, (de)                          ; its duration
    ld b, a
    inc de
    push hl                             ; -> step
    ld a, (de)
    ld l, a
    inc de
    ld a, (de)
    ld h, a                             ; HL = the offset of its frame
    inc de                              ; DE -> the offset of its runs (a tile one)
    push de
    ld de, (_aTable)
    add hl, de
    ex de, hl                           ; DE = its frame
    pop hl
    ex (sp), hl                         ; HL -> step, (sp) -> the offset of its runs
    inc hl
    inc hl
    inc hl
    inc hl
    inc hl                              ; -> frame
    ld a, (hl)
    cp a, e
    jr nz, 5$
    inc hl
    ld a, (hl)
    cp a, d
    jr z, 8$                            ; the frame it shows already
    dec hl
5$: ld (hl), e
    inc hl
    ld (hl), d                          ; HL -> frame + 1
    bit 7, c
    jr z, 7$                            ; a palette one
    pop de                              ; a tile one: its runs
    push bc
    ld a, (de)
    inc de
    push hl
    ld l, a
    ld a, (de)
    ld h, a
    ld de, (_aTable)
    add hl, de
    ex de, hl
    pop hl
    ld bc, #-(A_FRAME + 1)
    add hl, bc                          ; the animation
    call _GSLa_list
    pop bc
    jr 9$
7$: pop de                              ; a palette one: its colours due
    dec hl
    dec hl                              ; -> due
    ld a, (hl)
    or a, a
    jr nz, 9$
    inc (hl)
    ld de, #-A_DUE
    add hl, de
    ex de, hl                           ; DE = the animation
    ld a, (_pCount)
    ld l, a
    inc a
    ld (_pCount), a
    ld h, #0
    add hl, hl
    push bc
    ld bc, #_pQueue
    add hl, bc
    pop bc
    ld (hl), e
    inc hl
    ld (hl), d
    ld a, #1
    ld (_aPending), a
    jr 9$
8$: pop de
9$: ld a, b
    bit 1, c
    ret z
    xor a, a
    ret
6$: inc hl                              ; the turn over: its first step again. -> flags
    ld c, (hl)
    inc hl                              ; -> step
    push hl
    inc hl
    inc hl                              ; -> entry
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a
    inc hl
    inc hl
    ld e, (hl)                          ; its tiles, or entries
    inc hl
    ld a, (hl)                          ; its steps
    dec a
    ld b, a                             ; B = left from now
    inc hl
    ld d, #0
    bit 7, c
    jr nz, 61$
    ld e, (hl)                          ; a palette one: past its runs
    inc hl
    add hl, de
    add hl, de
    jr 62$
61$: add hl, de                         ; a tile one: past its places and its all-runs offset
    add hl, de
    inc hl
    inc hl
62$: ex de, hl                          ; DE = the first step
    pop hl                              ; -> step
    ld (hl), e
    inc hl
    ld (hl), d
    dec hl
    dec hl
    dec hl                              ; -> left
    ld (hl), b
    inc hl
    inc hl                              ; -> step
    jp 20$
  __endasm;
}

void GSL_animUpdate (void) __naked
{
  __asm
    ld hl, #_aCountdown
    dec (hl)
    ret nz
    ld a, (_aCount)                     ; the soonest step is due: every counting
    or a, a                             ; animation on by the span, the ones that
    jr z, 9$                            ; run out a step on
    ld b, a
    ld a, (_aSpan)
    ld c, a
    ld e, #0xFF                         ; the soonest after
    ld hl, #_cTimers
1$: ld a, (hl)
    or a, a
    jr z, 3$                            ; not counting
    sub a, c
    jr z, 4$                            ; runs out now
    ld (hl), a
2$: cp a, e
    jr nc, 3$
    ld e, a
3$: inc hl
    djnz 1$
    ld a, e
    ld (_aSpan), a
    ld (_aCountdown), a
    ret
4$: push hl
    push bc
    push de
    ld de, #_cTimers
    or a, a
    sbc hl, de                          ; its number
    add hl, hl
    add hl, hl
    add hl, hl
    add hl, hl
    ld de, #_anims
    add hl, de
    call _GSLa_stepOn                   ; A = the ticks of its new step, or 0
    pop de
    pop bc
    pop hl
    ld (hl), a
    or a, a
    jr nz, 2$
    jr 3$
9$: ld a, #0xFF                         ; nothing plays
    ld (_aSpan), a
    ld (_aCountdown), a
    ret
  __endasm;
}

unsigned char GSL_animVBlank (unsigned char budget) __naked
{
  (void)budget;                         /* in A */
  __asm
    ld c, a
    ld a, (_aPending)
    or a, a
    ret z                               ; nothing to write, nothing waiting
    ld a, c
    ld (_vLeft), a
    ld a, i                             ; interrupts off, the state of the caller kept: ld a,i
    jp pe, 1$                           ; copies IFF2 to P/V, read twice because an
    ld a, i                             ; interrupt taken during the first read leaves
1$: di                                  ; P/V clear on NMOS Z80s
    push af
    ld a, (_pCount)
    or a, a
    call nz, writeColours
    ld a, (_tCount)
    or a, a
    call nz, writeTiles
    ld a, (_tCount)                     ; only tiles may still wait
    ld (_aPending), a
    pop bc                              ; C: the flags ld a,i left
    ld a, (_aWaiting)
    bit 2, c                            ; P/V: interrupts were on
    ret z
    ei
    ret

; the palette animations due: their colours, run after run
writeColours:
    ld b, a
    ld hl, #_pQueue
1$: ld e, (hl)
    inc hl
    ld d, (hl)
    inc hl
    push hl
    push bc
    ld hl, #A_DUE
    add hl, de
    ld (hl), #0                         ; written now
    inc hl
    ld e, (hl)
    inc hl
    ld d, (hl)                          ; DE = its colours
    inc hl
    ld a, (hl)                          ; its runs
    ld (_vRuns), a
    inc hl
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a                             ; HL = the runs
2$: ld a, (hl)                          ; a run: its first entry
    inc hl
    out (VDP_CONTROL), a
    ld a, #0xC0
    out (VDP_CONTROL), a                ; CRAM, a write
    ld b, (hl)                          ; its length
    inc hl
    ex de, hl
    ld c, #VDP_DATA
    otir                                ; its colours
    ex de, hl
    ld a, (_vRuns)
    dec a
    ld (_vRuns), a
    jr nz, 2$
    pop bc
    pop hl
    djnz 1$
    xor a, a
    ld (_pCount), a
    ret

; the tile animations waiting, the oldest first, up to the budget
writeTiles:
    xor a, a
    ld (_vWrote), a
1$: ld a, (_tHead)
    add a, a
    ld e, a
    ld d, #0
    ld hl, #_tQueue
    add hl, de
    ld e, (hl)
    inc hl
    ld d, (hl)                          ; DE = the oldest
    ld hl, #A_DUE
    add hl, de                          ; HL -> its tiles waiting
    ld a, (_vLeft)
    scf
    sbc a, (hl)                         ; its tiles, and one more for itself
    jr c, 5$                            ; they do not all fit
    ld (_vLeft), a
    ld a, (hl)
    ld (hl), #0
    push de
    call writeSome                      ; all of them
    pop hl
    inc hl
    inc hl                              ; -> flags
    res 6, (hl)                         ; F_QUEUED: out of the queue
    ld a, (_tHead)
    inc a
    and a, #GSL_ANIM_TILE_MAX - 1
    ld (_tHead), a
    ld a, #1
    ld (_vWrote), a
    ld hl, #_tCount
    dec (hl)
    jr nz, 1$
    ret
5$: ld a, (_vWrote)                     ; they wait, whole: the next VBlank starts with
    or a, a                             ; them - unless they are the first, alone over
    ret nz                              ; the budget: what fits, now
    ld a, (_vLeft)
    sub a, #2                           ; one for itself, and a tile at least
    ret c
    inc a                               ; the tiles that fit
    ld b, a
    ld a, (hl)
    sub a, b
    ld (hl), a
    xor a, a
    ld (_vLeft), a
    ld a, b

; write A tiles of the animation whose tiles waiting HL points at, from its
; first run waiting
writeSome:
    ld (_vToWrite), a
    ld b, a
    ld a, (_aWaiting)
    sub a, b
    ld (_aWaiting), a
    inc hl
    inc hl
    inc hl                              ; -> its first run waiting
    push hl
    ld a, (hl)
    inc hl
    ld h, (hl)
    ld l, a
1$: ld c, #VDP_CONTROL
    outi                                ; the VRAM address of the run
    outi
    ld e, (hl)
    inc hl
    ld d, (hl)                          ; DE = its patterns
    inc hl
    ld a, (_vToWrite)
    sub a, (hl)
    jr c, 3$                            ; fewer than its tiles: part of it
    ld (_vToWrite), a
    ld a, (hl)                          ; all of it
    inc hl
    ex de, hl
    ld c, #VDP_DATA
    call outTiles
    ex de, hl                           ; HL -> the next run
    ld a, (_vToWrite)
    or a, a
    jr nz, 1$
    ex de, hl
    pop hl                              ; -> its first run waiting: the next
    ld (hl), e
    inc hl
    ld (hl), d
    ret
3$: add a, (hl)                         ; part of the run: its first tiles, and the run
    push hl                             ; keeps the rest. -> its tiles
    ex de, hl
    ld c, #VDP_DATA
    call outTiles
    ex de, hl                           ; DE = its patterns past them
    pop hl
    ld a, (_vToWrite)                   ; the tiles written (OUTI counts B down)
    ld b, a
    ld a, (hl)
    sub a, b
    ld (hl), a                          ; its tiles left
    dec hl
    ld (hl), d
    dec hl
    ld (hl), e                          ; its patterns
    dec hl
    dec hl                              ; -> its address: 32 x B on
    ld a, b
    rrca
    rrca
    rrca
    ld c, a
    and a, #0x1F
    ld d, a                             ; 32 x B, high
    ld a, c
    and a, #0xE0                        ; and low
    add a, (hl)
    ld (hl), a
    inc hl
    ld a, d
    adc a, (hl)
    ld (hl), a
    dec hl                              ; this run is its first waiting now: the
    ex de, hl                           ; runs before it in this call are written
    pop hl                              ; -> its first run waiting
    ld (hl), e
    inc hl
    ld (hl), d
    ret

; A tiles from HL through port C
outTiles:
    .rept 32
    outi
    .endm
    dec a
    jr nz, outTiles
    ret
  __endasm;
}
