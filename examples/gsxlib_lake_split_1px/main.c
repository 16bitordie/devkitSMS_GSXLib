/* GSXLib 1-pixel raster: SPLIT lake - background wobble on top, foreground
 * wobble on the bottom, with a plain playfield strip between them.
 *
 *   lines   0- 31   top band     lake (background): line i at (i+1)/32 of the
 *                                 camera + water wobble - recedes into the scene,
 *                                 easing to 1:1 at line 31 (meets the playfield)
 *   lines  32-159   playfield     the GSXLib-scrolled map at 1:1
 *   lines 160-191   bottom band   lake foreground: line i at (32+i)/32 of the
 *                                 camera + the same water wobble - 1:1 at line
 *                                 160 (meets the playfield) accelerating to ~2x
 *                                 at line 191 (nearest water, at your feet)
 *
 * Each band is an INDEPENDENT run of the exact proven HALT machinery of
 * gsxlib_lake_1px: enable the line IRQ, HALT-lock 32 one-pixel scroll writes,
 * disable the line IRQ. The top band self-syncs to scanline 0 from vblank
 * (as always); the bottom band is reached by a V-counter busy-wait to line
 * BOTTOM_SYNC_LINE, then re-enabling the line IRQ so its first HALT locks to
 * line 160 the same way the top band's locks to line 0.
 *
 * This is correctness-first: the busy-wait to the bottom band spins the CPU
 * through the playfield lines (the earlier attempt that slept there with a
 * rescheduled line counter mislocked every scroll write - hence the block
 * movement and background tearing). BOTTOM_SYNC_LINE is the one tuning knob:
 * the scanline whose start pre-latches the bottom band's first value. Nudge
 * it if the bottom band doesn't sit exactly at line 160.
 *
 * Both bands share the 4px water wobble at the same phase, so the two sheets
 * ripple in lock-step; only the depth gradient differs. Assets, map and
 * crt0_raster.s are shared with the other 1px examples.
 *
 * Controls: Left/Right scroll, button 1 = 8px/frame turbo,
 * hold button 2 = flat A/B reference.
 */

#include "SMSlib.h"
#include "GSXLib.h"
#include "assets.h"

#define SCREEN_WIDTH        256
#define BAND_LINES          32          /* each band is 32 one-pixel strips */
#define BOTTOM_SYNC_LINE    159         /* pre-latch the bottom band during this line
                                           (its first value shows on line 160) */

/* shared with the asm ISR / band loops (must be non-static globals) */
volatile unsigned char vblankFlag;
volatile unsigned char padState;            /* active-high buttons (PORT_A_KEY_* bits) */
unsigned char rasterTop[BAND_LINES];        /* reg-8 value per top-band scanline */
unsigned char rasterBottom[BAND_LINES];     /* reg-8 value per bottom-band scanline */
unsigned char playfieldScroll;              /* reg-8 value for the middle strip */
unsigned char wobblePhase;

/* two sine periods (the 32-entry wave, doubled), amplitude 4px, so the
   per-line loop can walk sine64[phase & 31] for 32 steps without masking
   the index (phase&31 + 31 <= 62 < 64). */
const signed char sine64[64] = {
    0,  1,  2,  2,  3,  3,  4,  4,  4,  4,  4,  3,  3,  2,  2,  1,
    0, -1, -2, -2, -3, -3, -4, -4, -4, -4, -4, -3, -3, -2, -2, -1,
    0,  1,  2,  2,  3,  3,  4,  4,  4,  4,  4,  3,  3,  2,  2,  1,
    0, -1, -2, -2, -3, -3, -4, -4, -4, -4, -4, -3, -3, -2, -2, -1
};

/* TOP band: background layered-parallax position (line i at (i+1)/32 of the
   camera, slow/far at line 0 easing to 1:1 at line 31) + the flowing sine
   ripple. acc accumulates x*8 so its high byte is (x*(i+1))>>5 mod 256. */
static void buildTop (unsigned int x, unsigned char phase)
{
  unsigned int acc = 0;
  unsigned int step = x << 3;
  const signed char *sptr = sine64 + (phase & 31);
  unsigned char *rptr = rasterTop;
  unsigned char i;
  for (i = 0; i != BAND_LINES; ++i) {
    acc += step;
    *rptr++ = (unsigned char)(0 - ((acc >> 8) + *sptr++));
  }
}

/* BOTTOM band: foreground position (line i at (32+i)/32 of the camera: 1:1 at
   line 160 - its top edge, blending into the playfield above - accelerating
   to ~2x at line 191, the nearest water at the viewer's feet) + the same sine
   ripple. acc starts at x*8*31 and adds x*8 per line, so it holds x*8*(32+i)
   and its high byte is (x*(32+i))>>5 mod 256. The 16-bit overflow is harmless
   (only the high byte is used, the scroll register is mod 256). Same phase as
   the top so both water sheets ripple alike. */
static void buildBottom (unsigned int x, unsigned char phase)
{
  unsigned int acc = x * 248;               /* x*8*31 */
  unsigned int step = x << 3;               /* +x*8 per line */
  const signed char *sptr = sine64 + (phase & 31);
  unsigned char *rptr = rasterBottom;
  unsigned char i;
  for (i = 0; i != BAND_LINES; ++i) {
    acc += step;                            /* x*8*(32+i) */
    *rptr++ = (unsigned char)(0 - ((acc >> 8) + *sptr++));
  }
}

/* ---- our IRQ handler (vectored from the shared crt0_raster.s at 0x38) ----
   line interrupt: acknowledge and return (the band loops do the scroll
   writes, woken by HALT); frame interrupt: flag vblank and read the pad. */
void rasterISR (void) __naked
{
__asm
    push af
    in a, (#0xBF)               ; read VDP status -> ACKs the IRQ; bit7 = frame flag
    rlca                        ; bit7 -> carry
    jr c, _ri_frame
    pop af                      ; line interrupt: minimal path
    ei
    reti
_ri_frame:
    push hl
    ld a, #0x01
    ld (_vblankFlag), a
    in a, (#0xDC)               ; controller port 1
    cpl                         ; SMS buttons are active-low -> make active-high
    ld (_padState), a
    pop hl
    pop af
    ei
    reti
__endasm;
}

/* ---- TOP band: scanlines 0-31, HALT-locked (identical to gsxlib_lake_1px) ----
   Entered in vblank with the line IRQ just enabled and reg 10 = 0. Pre-writes
   scanline 0's value (persists until line 0 latches it), HALT-locks 1..31,
   then writes the playfield value so lines 32.. show the plain playfield. */
void doTopBand (void) __naked
{
__asm
    di
    ld hl, #_rasterTop
    in a, (#0xBF)              ; clear any pending line IRQ (so HALT #1 locks on line 0)
    ld a, (hl)                 ; the value of scanline 0, written now (still in vblank)...
    out (#0xBF), a            ; ...latches at the start of scanline 0
    ld a, #0x88
    out (#0xBF), a
    inc hl
    ld b, #31                  ; scanlines 1..31
_tb_loop:
    ei
    halt                       ; wake on line N
    ld a, (hl)
    out (#0xBF), a              ; write the value of line N+1 (latches next line)
    ld a, #0x88
    out (#0xBF), a
    inc hl
    djnz _tb_loop
    ei
    halt                       ; wake on line 31
    ld a, (_playfieldScroll)
    out (#0xBF), a             ; lines 32.. show the plain playfield
    ld a, #0x88
    out (#0xBF), a
    ret
__endasm;
}

/* ---- BOTTOM band: scanlines 160-191, HALT-locked ----
   Entered during line BOTTOM_SYNC_LINE (159) with the line IRQ just enabled
   and reg 10 = 0. Same structure as doTopBand but mid-screen: pre-writes line
   160's value during line 159, then HALT-locks 161..191. No trailing write -
   line 192+ is vblank, and the next frame's GSL_VBlank + top band own line 0. */
void doBottomBand (void) __naked
{
__asm
    di
    ld hl, #_rasterBottom
    in a, (#0xBF)              ; clear any pending line IRQ
    ld a, (hl)                 ; the value of scanline 160, written during line 159...
    out (#0xBF), a            ; ...latches at the start of scanline 160
    ld a, #0x88
    out (#0xBF), a
    inc hl
    ld b, #31                  ; scanlines 161..191
_bb_loop:
    ei
    halt                       ; wake on line N
    ld a, (hl)
    out (#0xBF), a              ; write the value of line N+1 (latches next line)
    ld a, #0x88
    out (#0xBF), a
    inc hl
    djnz _bb_loop
    ret
__endasm;
}

void main (void)
{
  unsigned int ks, pos, room, x;
  unsigned char i;
  signed char dx, speed;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);            /* clear VRAM */

  SMS_loadTiles(background_tiles, 0, background_tiles_size);
  SMS_loadBGPalette(background_palette);

  GSL_initializeMap(scrolltable, metatiles);
  GSL_positionWindow(0, 0);
  GSL_refreshVDP();

  /* build the first frame's top-band table before the loop (the bottom-band
     table is rebuilt every frame inside the loop) */
  x = GSL_getCurrentX();
  playfieldScroll = (unsigned char)(0 - x);
  buildTop(x, wobblePhase);

  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
  SMS_setLineCounter(0);                        /* underflow every scanline while the line IRQ is on */
  SMS_VDPturnOnFeature(VDPFEATURE_FRAMEIRQ);    /* reg1 bit5: frame interrupt */
  SMS_displayOn();

  for (;;) {
    /* === wait for vblank (frame ISR sets the flag), then commit the frame === */
    vblankFlag = 0;
    __asm ei __endasm;
    while (!vblankFlag) { __asm halt __endasm; }
    __asm di __endasm;

    GSL_VBlank();                               /* commit camera P, write base scroll */

    /* === TOP BAND (scanlines 0-31): the proven pattern, line IRQ on just for it === */
    SMS_enableLineInterrupt();
    doTopBand();
    SMS_disableLineInterrupt();

    /* === MIDDLE (free-running active display, line IRQ off): the game work ===
       build THIS frame's bottom band from the just-committed position P
       (getCurrentX before scrolling), then scroll for the NEXT frame and
       build its top band. Both bands of this frame therefore show P. */
    x = GSL_getCurrentX();                       /* P, committed by GSL_VBlank above */
    playfieldScroll = (unsigned char)(0 - x);
    ++wobblePhase;

    ks = padState;
    if (ks & PORT_A_KEY_2)                        /* flat A/B reference on both bands */
      for (i = 0; i != BAND_LINES; ++i) rasterBottom[i] = playfieldScroll;
    else
      buildBottom(x, wobblePhase);               /* this frame's bottom band */

    speed = (ks & PORT_A_KEY_1) ? 8 : 1;
    dx = 0;
    if (ks & PORT_A_KEY_LEFT) {
      pos = GSL_getCurrentX();
      dx = -((pos >= (unsigned int)speed) ? speed : (signed char)pos);
    } else if (ks & PORT_A_KEY_RIGHT) {
      /* stop 8px short of the map's right edge (see PARALLAX.md) */
      room = GSL_getMapWidthInPixels() - SCREEN_WIDTH - 8 - GSL_getCurrentX();
      dx = (room >= (unsigned int)speed) ? speed : (signed char)room;
    }

    GSL_scroll(dx, 0);                           /* advance to P' for the NEXT frame */

    x = GSL_getCurrentX();                        /* P' */
    if (ks & PORT_A_KEY_2)
      for (i = 0; i != BAND_LINES; ++i) rasterTop[i] = (unsigned char)(0 - x);
    else
      buildTop(x, wobblePhase);                   /* next frame's top band */

    /* === reach the bottom band by SLEEPING, not spinning ===
       With reg 10 = 0 the line IRQ fires every scanline, so one HALT == one
       line. Count exactly (BOTTOM_SYNC_LINE - current line) HALTs to arrive at
       line 159 with the CPU asleep between lines: each of the ~110 playfield
       lines then costs a bare ISR (~80 cycles) instead of a full 228-cycle
       busy-spin.

       Note: reg 10 is kept = 0 for the WHOLE frame on purpose. A single long
       sleep (arming reg 10 to a large value to skip the middle in one wake)
       looks tempting but does NOT work: the VDP reloads the line counter only
       on underflow during active display, so after such a sleep the counter is
       stuck at the armed value and the next per-line HALT oversleeps by that
       much - the bottom band then lands somewhere different every frame
       (violent shaking). So the per-line HALT-count is the floor here. */
    {
      unsigned char vc = SMS_getVCount();
      unsigned char togo = (vc < BOTTOM_SYNC_LINE) ? (unsigned char)(BOTTOM_SYNC_LINE - vc) : 0;
      __asm in a, (#0xBF) __endasm;             /* drop any stale line-IRQ flag */
      SMS_enableLineInterrupt();                 /* reg 10 = 0: one IRQ per scanline */
      while (togo--) { __asm ei __endasm; __asm halt __endasm; }
    }

    /* === BOTTOM BAND (scanlines 160-191): line IRQ already on, first HALT
       locks to line 160 exactly as the top band's locks to line 0 === */
    doBottomBand();
    SMS_disableLineInterrupt();
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"GSXLib","GSXLib 1px split lake (bg top + fg bottom)","zero-jitter single-scanline split raster: background lake on top, foreground lake on the bottom");
