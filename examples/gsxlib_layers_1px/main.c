/* GSXLib 1-pixel raster: layered parallax with ZERO jitter (HALT method).
 *
 * The other raster examples run the per-strip writes from a line-interrupt
 * handler. From C that tops out at 2-scanline strips: the SMSlib ISR
 * dispatch (~300 cycles) is longer than one scanline (228), and the
 * variable interrupt-acceptance latency (0..~23 cy, depending on which
 * instruction the CPU was running) jitters the write point line to line.
 *
 * This example reaches a true 1-scanline gradient with NO jitter by using
 * the classic HALT technique:
 *
 *   - a custom crt0 (crt0_raster.s) points the IRQ vector at our own tiny
 *     ISR instead of SMSlib's;
 *   - the line ISR does the strict minimum: acknowledge the interrupt and
 *     return (the scroll write is NOT done in the ISR);
 *   - during the effect band the main code sits in `ei : halt`. Because
 *     HALT is the *only* instruction running when the interrupt arrives,
 *     acceptance latency is constant - so the OUT that follows each HALT
 *     lands at the exact same point on every scanline. Zero jitter.
 *
 * Cost: the CPU is dedicated to the band while it runs (here 32 scanlines,
 * ~12% of the frame). A real game would only spend the band's worth of
 * lines here and do its logic on the remaining active lines.
 *
 * Effect: 32 one-pixel layers, line i scrolling at (i+1)/32 of the camera
 * speed (far/slow at the top, blending into the 1:1 playfield below) -
 * gsxlib_layers, but per single scanline.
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

/* build the per-scanline table: line i at (i+1)/32 of the camera speed.
   In its own function so SDCC keeps acc/step/pointer in registers (no stack
   spilling) and needs no per-line shift: accumulate x*8, the high byte of
   acc is (x*(i+1))>>5 mod 256 - free on the Z80. */
static void buildTable (unsigned int x)
{
  unsigned int acc = 0;
  unsigned int step = x << 3;
  unsigned char *rptr = rasterTable;
  unsigned char i;
  for (i = 0; i != BAND_LINES; ++i) {
    acc += step;
    *rptr++ = (unsigned char)(0 - (acc >> 8));
  }
}

/* ---- our IRQ handler (vectored from crt0_raster.s at 0x38) ----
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
   entered with interrupts disabled, on the last vblank line (see main).

   The VDP latches the horizontal scroll at the *start* of each scanline,
   so the value a line shows must be written during the PREVIOUS line.
   Hence scanline 0's value is pre-written here, before the loop (we are
   still on the last vblank line); then each `ei : halt` wakes on line N
   and writes line N+1's value. HALT parks the CPU on a 4-cycle
   instruction so interrupt acceptance latency is constant -> the OUT
   lands at the same point on every line. Zero jitter. */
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
       vblank. The table costs ~32 16-bit shifts; doing it in vblank, on top
       of a GSL_VBlank that peaks when it redraws a whole column at a metatile
       boundary, could push the band start past scanline 0 (first lines flat,
       the effect shifted down - the occasional glitch when moving). Built
       here, the vblank critical path is just GSL_VBlank, so the band always
       locks to line 0. GSL_getCurrentX is already final after GSL_scroll;
       GSL_VBlank doesn't change it.
       line i = (i+1)/32 of the camera, plus the playfield value below. */
    x = GSL_getCurrentX();
    playfieldScroll = (unsigned char)(0 - x);
    if (ks & PORT_A_KEY_2) {
      for (i = 0; i != BAND_LINES; ++i)
        rasterTable[i] = playfieldScroll;       /* flat A/B reference */
    } else {
      buildTable(x);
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
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"GSXLib","GSXLib 1px layers (HALT method)","zero-jitter single-scanline raster parallax over a GSXLib playfield");
