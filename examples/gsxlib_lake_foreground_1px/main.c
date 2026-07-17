/* GSXLib 1-pixel composite raster: FOREGROUND parallax + water wobble.
 *
 * The foreground counterpart of gsxlib_lake_1px. It composes (PARALLAX.md
 * §6) the same two per-scanline terms, but the positional one is the
 * *foreground* gradient of gsxlib_foreground_1px instead of the background
 * one - read those two READMEs first:
 *
 *   - POSITIONAL (foreground): line i at (63-i)/32 of the camera speed, so
 *     the top line runs ~2x the playfield and each line below is slower,
 *     easing down to exactly 1:1 at the band's last line (seamless blend);
 *     frozen when idle
 *   - BOUNDED (wobble): a 4px sine, one full period down the 32 lines, with
 *     a per-frame phase so the ripple flows; always animating, even idle
 *
 * The result is a rippling surface *nearer than the playfield* sweeping
 * past overhead - a foreground water/lava sheet, cave-mouth reflection,
 * low mist - at single-scanline resolution, rock-steady (HALT method,
 * zero jitter). The raster machinery and crt0 are shared with
 * gsxlib_layers_1px unchanged.
 *
 * Controls: Left/Right scroll, button 1 = 8px/frame turbo,
 * hold button 2 = flat A/B reference.
 */

#include "SMSlib.h"
#include "GSXLib.h"
#include "assets.h"

#define SCREEN_WIDTH    256
#define BAND_LINES      32          /* one-pixel strips covering scanlines 0-31 */

/* shared with the asm ISR / band loop (must be non-static globals) */
volatile unsigned char vblankFlag;
volatile unsigned char padState;            /* active-high buttons (PORT_A_KEY_* bits) */
unsigned char rasterTable[BAND_LINES];      /* reg-8 value for each band scanline */
unsigned char playfieldScroll;              /* reg-8 value for the rest of the screen */
unsigned char wobblePhase;

/* two sine periods (the 32-entry wave, doubled), amplitude 4px. Doubling
   lets the per-line loop walk a pointer from sine64[phase & 31] for 32
   steps without ever masking the index (phase&31 + 31 <= 62 < 64). */
const signed char sine64[64] = {
    0,  1,  2,  2,  3,  3,  4,  4,  4,  4,  4,  3,  3,  2,  2,  1,
    0, -1, -2, -2, -3, -3, -4, -4, -4, -4, -4, -3, -3, -2, -2, -1,
    0,  1,  2,  2,  3,  3,  4,  4,  4,  4,  4,  3,  3,  2,  2,  1,
    0, -1, -2, -2, -3, -3, -4, -4, -4, -4, -4, -3, -3, -2, -2, -1
};

/* build the per-scanline table: foreground-parallax position + sine ripple.
   In its own function so SDCC keeps acc/step/pointers in registers (no
   stack spilling). The foreground term is the gsxlib_foreground_1px trick
   run backwards: acc starts at x*8*64 and *subtracts* x*8 per line, so
   after the i-th step it holds x*8*(63-i) and its high byte is
   (x*(63-i))>>5 mod 256 - free on the Z80. The 16-bit overflow is
   harmless: only the high byte is used and the scroll register is mod 256.
   The wobble walks a pointer into the doubled sine table, no index masking. */
static void buildTable (unsigned int x, unsigned char phase)
{
  unsigned int acc = x << 9;                /* x*8*64 */
  unsigned int step = 0 - (x << 3);         /* -x*8 per line */
  const signed char *sptr = sine64 + (phase & 31);
  unsigned char *rptr = rasterTable;
  unsigned char i;
  for (i = 0; i != BAND_LINES; ++i) {
    acc += step;                            /* x*8*(63-i) */
    *rptr++ = (unsigned char)(0 - ((acc >> 8) + *sptr++));
  }
}

/* ---- our IRQ handler (vectored from the shared crt0_raster.s at 0x38) ----
   line interrupt: just acknowledge and return (the band loop does the
   scroll writes, woken by HALT); frame interrupt: flag vblank and read
   the controller, since SMSlib's own ISR no longer runs */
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

/* ---- the zero-jitter band: 32 scanlines, one HALT-locked write each ----
   identical to gsxlib_layers_1px: scanline 0's value is pre-written on the
   last vblank line (the VDP latches hscroll at the start of each line),
   then each `ei : halt` writes the next line's value at a constant offset
   (HALT keeps interrupt-acceptance latency fixed -> zero jitter). */
void doRasterBand (void) __naked
{
__asm
    di                         ; we may enter with IRQs on (enableLineInterrupt ends in ei);
                               ; keep the pre-write atomic, the loop ei re-enables them
    ld hl, #_rasterTable
    in a, (#0xBF)              ; clear any pending line IRQ (so HALT #1 locks on line 0)
    ld a, (hl)                 ; the value of scanline 0, written now (still in vblank)...
    out (#0xBF), a            ; ...latches at the start of scanline 0
    ld a, #0x88
    out (#0xBF), a
    inc hl
    ld b, #31                  ; remaining scanlines 1..31
_rb_loop:
    ei
    halt                       ; wake on line N
    ld a, (hl)
    out (#0xBF), a              ; write the value of line N+1 (latches next line)
    ld a, #0x88
    out (#0xBF), a
    inc hl
    djnz _rb_loop
    ; write the playfield scroll during line 31 so line 32 onward is the playfield
    ei
    halt
    ld a, (_playfieldScroll)
    out (#0xBF), a
    ld a, #0x88
    out (#0xBF), a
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

  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
  SMS_setLineCounter(0);                        /* underflow every scanline (while line IRQ is on) */
  SMS_VDPturnOnFeature(VDPFEATURE_FRAMEIRQ);    /* reg1 bit5: frame interrupt */
  SMS_displayOn();
  /* the line IRQ is enabled only around the band each frame: lines 32-191
     then cost nothing (a single HALT waits for the frame IRQ), instead of
     ~230 wasted line IRQs per frame */

  for (;;) {
    /* active display: read input (filled by the frame ISR) and scroll */
    ks = padState;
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

    GSL_scroll(dx, 0);

    /* build the per-scanline table now, on the idle active lines - NOT in
       vblank. The table costs ~32 16-bit adds; doing it in vblank, on top
       of a GSL_VBlank that peaks when it redraws a whole column at a metatile
       boundary, could push the band start past scanline 0 (first lines flat,
       the effect shifted down - the occasional glitch when moving). Built
       here, the vblank critical path is just GSL_VBlank, so the band always
       locks to line 0. GSL_getCurrentX is already final after GSL_scroll;
       GSL_VBlank doesn't change it.
       Each line = foreground-parallax position + sine ripple; the wobble
       phase advances once per frame. */
    x = GSL_getCurrentX();
    playfieldScroll = (unsigned char)(0 - x);
    ++wobblePhase;
    if (ks & PORT_A_KEY_2) {
      for (i = 0; i != BAND_LINES; ++i)
        rasterTable[i] = playfieldScroll;       /* flat A/B reference */
    } else {
      buildTable(x, wobblePhase);
    }

    /* wait for vblank (frame ISR sets the flag) */
    vblankFlag = 0;
    __asm ei __endasm;
    while (!vblankFlag) { __asm halt __endasm; }

    __asm di __endasm;
    GSL_VBlank();                 /* engine updates + base scroll write (in vblank) */

    /* run the band: enable the line IRQ just for it. doRasterBand pre-writes
       scanline 0's value (it persists through the rest of vblank until line 0
       latches it), then HALT-locks each remaining write. With reg10=0 there
       are NO line IRQs on vblank lines 193-261, so the first HALT lands
       cleanly on scanline 0 - no busy-wait, and the band can't be skipped
       when GSL_VBlank runs long (which was the flat-water flash) */
    SMS_enableLineInterrupt();
    doRasterBand();               /* pre-write + 32 HALT-locked 1px writes, then playfield */
    SMS_disableLineInterrupt();
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"GSXLib","GSXLib 1px lake foreground (fg parallax + wobble)","zero-jitter single-scanline composite raster: foreground parallax plus water wobble");
