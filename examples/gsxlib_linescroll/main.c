/* GSXLib per-line raster effects - one effect per ROM, selected at build
 * time with -DLINE_MODE=N (the Makefile builds all four):
 *
 *   0  gsxlib_wobble.sms   water wobble: a sine wave (amplitude 4px)
 *                          rippling through the lines - bounded phase,
 *                          the classic SMS water/heat effect
 *   1  gsxlib_flow.sms     flow gradient: each strip drifts at its own
 *                          constant speed over the camera, 2.0 px/frame
 *                          at the top easing to 0.25 at the bottom -
 *                          visible even when idle
 *   2  gsxlib_elastic.sms  elastic: strips lead the camera motion with
 *                          graduated speeds up to a graduated cap, and
 *                          ease back into alignment when you stop
 *   3  gsxlib_layers.sms   layered parallax: gsxlib_parallax taken to
 *                          2px strips - strip i at (i+1)/16 of the
 *                          camera speed, frozen when idle, blending
 *                          into the playfield at the bottom
 *
 * The effect band is scanlines 0-31 (15 two-scanline raster strips plus
 * the playfield entry landing on line 31); scanlines 32-191 are the
 * GSXLib-scrolled playfield at 1:1. Two scanlines is the minimum stable
 * granularity from C: the SMSlib ISR dispatch plus a C handler costs
 * ~300 cycles, more than one 228-cycle scanline (see PARALLAX.md).
 *
 * The band is the map's periodic top row, so the engine's column updates
 * stay seamless at any per-line offset (the golden rule of PARALLAX.md).
 *
 * Controls: Left/Right scroll, button 1 = 8px/frame turbo,
 * hold button 2 = flat A/B reference (same raster machinery, no effect).
 */

#include "SMSlib.h"
#include "GSXLib.h"
#include "assets.h"

#ifndef LINE_MODE
#define LINE_MODE 0
#endif

#if LINE_MODE == 0
#define MODE_NAME "water wobble"
#elif LINE_MODE == 1
#define MODE_NAME "flow gradient"
#elif LINE_MODE == 2
#define MODE_NAME "elastic"
#elif LINE_MODE == 3
#define MODE_NAME "layered parallax"
#else
#error LINE_MODE must be 0..3
#endif

#define SCREEN_WIDTH    256
#define EFFECT_STRIPS   15          /* 2-scanline strips covering lines 0-30 */
#define LAST_INDEX      EFFECT_STRIPS   /* lineScroll[15] = playfield value;
                                           it lands on line 31, clipping the last
                                           (periodic) water line instead of the trees */

volatile unsigned char lineIdx;
unsigned char lineScroll[EFFECT_STRIPS + 1]; /* reg 8 value per strip + playfield */

#if LINE_MODE == 0
unsigned char wobblePhase;
/* one sine period, amplitude 4px */
const signed char sine16[16] =
  { 0, 2, 3, 4, 4, 4, 3, 2, 0, -2, -3, -4, -4, -4, -3, -2 };
#elif LINE_MODE == 1
unsigned int flowAcc[EFFECT_STRIPS];          /* 8.8 fixed-point flow accumulators */
#elif LINE_MODE == 2
signed int lag[EFFECT_STRIPS];                /* 8.8 signed lags */
#endif

/* line interrupt, firing every 2 scanlines inside the effect band: apply
   the next strip's scroll. The write from the line-k handler becomes
   effective on line k+2 (see PARALLAX.md), so the walk starts at index 1
   - the VBlank-written lineScroll[0] covers the first lines. After the
   last value, reg 10 = 255 silences the chain for this frame */
void lineHandler (void)
{
  if (lineIdx > LAST_INDEX) return;       /* one trailing underflow fires */
  INLINE_SMS_setBGScrollX(lineScroll[lineIdx]);
  ++lineIdx;
  if (lineIdx > LAST_INDEX) SMS_setLineCounter(255);
}

void main (void)
{
  unsigned int ks, pos, room, x;
  unsigned char i;
  signed char dx, speed;
#if LINE_MODE == 2
  signed int m, in, cap, v;
#elif LINE_MODE == 3
  unsigned int acc;
#endif

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);            /* clear VRAM */

  SMS_loadTiles(background_tiles, 0, background_tiles_size);
  SMS_loadBGPalette(background_palette);

  /* initialize the scroll engine and draw the initial screen */
  GSL_initializeMap(scrolltable, metatiles);
  GSL_positionWindow(0, 0);
  GSL_refreshVDP();

  /* arm the raster machinery (the per-frame loop re-arms it each vblank) */
  lineIdx = LAST_INDEX + 1;
  SMS_setLineInterruptHandler(lineHandler);
  SMS_setLineCounter(255);
  SMS_enableLineInterrupt();

  /* hide the leftmost column, where the incoming tiles appear */
  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
  SMS_displayOn();

  for (;;) {
    /* active display: read input and decide how much to scroll,
       keeping the window inside the map boundaries */
    ks = SMS_getKeysStatus();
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

    SMS_waitForVBlank();
    GSL_VBlank();                 /* engine updates + base scroll write */

    /* build the per-strip table *now, inside vblank* (the synchronization
       rule of PARALLAX.md) */
    x = GSL_getCurrentX();
    if (ks & PORT_A_KEY_2) {
      /* flat A/B reference: identical raster machinery, no effect */
      for (i = 0; i != EFFECT_STRIPS; ++i)
        lineScroll[i] = (unsigned char)(0 - x);
    } else {
#if LINE_MODE == 0
      /* bounded phase: each strip offset by a sine of its position plus a
         per-frame phase, so the ripple flows down the band */
      ++wobblePhase;
      for (i = 0; i != EFFECT_STRIPS; ++i)
        lineScroll[i] = (unsigned char)(0 - (x + sine16[(i + wobblePhase) & 15]));
#elif LINE_MODE == 1
      /* flow gradient: each strip drifts at its own constant speed on top
         of the camera - 2.0 px/frame at the top easing to 0.25 at the
         bottom, integrated in 8.8 fixed point so the motion is smooth */
      for (i = 0; i != EFFECT_STRIPS; ++i) {
        flowAcc[i] += 0x0200 - ((unsigned int)i << 5);
        lineScroll[i] = (unsigned char)(0 - (x + (flowAcc[i] >> 8)));
      }
#elif LINE_MODE == 2
      /* elastic: while you move, each strip leads the camera with a
         graduated surplus speed; the lead is capped (graduated, ~24px at
         the top easing to ~2px) and always eases back toward perfect
         alignment - the band leans into the motion and straightens up
         when you stop */
      m = (signed int)dx * 17;          /* 8.8 surplus per gradient unit */
      in = (m << 4) - m;                /* top strip input = 15 units    */
      cap = 0x1860;                     /* top strip cap = ~24px         */
      for (i = 0; i != EFFECT_STRIPS; ++i) {
        v = lag[i] + in;
        v -= (v >> 4);                  /* ease back toward 0 (~6%/frame) */
        if (v > cap) v = cap; else if (v < -cap) v = -cap;
        lag[i] = v;
        lineScroll[i] = (unsigned char)(0 - (x + (v >> 8)));
        in -= m;
        cap -= 0x1A0;
      }
#else
      /* layered parallax, camera-relative like gsxlib_parallax but per
         2-scanline strip: strip i moves at (i+1)/16 of the camera speed
         - almost static at the top (far), blending smoothly into the 1:1
         playfield at the bottom. Frozen when idle. Exact products
         (computed incrementally) keep the motion smooth: no shared-step
         quantization jumps */
      acc = 0;
      for (i = 0; i != EFFECT_STRIPS; ++i) {
        acc += x;
        lineScroll[i] = (unsigned char)(0 - (acc >> 4));
      }
#endif
    }
    lineScroll[LAST_INDEX] = (unsigned char)(0 - x);    /* playfield */

    /* the top strip must own the scroll register before line 0 renders
       (GSL_VBlank just wrote the playfield value), then arm the chain:
       reg 10 = 1 underflows every 2 scanlines */
    INLINE_SMS_setBGScrollX(lineScroll[0]);
    lineIdx = 1;
    SMS_setLineCounter(1);
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,2,"GSXLib","GSXLib " MODE_NAME " example","per-line raster effect over a GSXLib playfield using 2-scanline strips");
