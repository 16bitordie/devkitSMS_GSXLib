/* GSXLib raster parallax example.
 *
 * Reference implementation of the strip model specified in
 * GSXLib/PARALLAX.md: the screen is split into horizontal bands of
 * scanlines ("strips"), each with its own X scroll, using the VDP line
 * interrupt. Three strips here:
 *
 *   scanlines   0-31   far layer    1/4 of the camera speed
 *   scanlines  32-63   near layer   1/2 of the camera speed
 *   scanlines  64-191  playfield    1:1 (the GSXLib-scrolled map)
 *
 * The two strip rows of the map hold horizontally periodic content
 * (period 8 tiles, dividing the 32-column nametable), so the engine's
 * column updates are seamless at any strip offset - see the golden
 * rule in PARALLAX.md. Use Left/Right to scroll (button 1 = turbo).
 */

#include "SMSlib.h"
#include "GSXLib.h"
#include "assets.h"

#define SCREEN_WIDTH        256

#define STRIP_COUNT         3
#define STRIP_HEIGHT_LINES  32      /* both raster strips are 32 scanlines tall */

volatile unsigned char stripIdx;
unsigned char stripScroll[STRIP_COUNT];     /* VDP reg 8 value per strip */

/* line interrupt: apply the next strip's scroll as soon as possible.
   With equal-height strips the line counter reloads itself with the
   same interval, so no re-arming is needed here (see PARALLAX.md for
   the one-interval-lookahead rule of unequal strips) */
void lineHandler (void)
{
  if (stripIdx >= STRIP_COUNT - 1) return;  /* playfield reached: nothing left */
  ++stripIdx;
  INLINE_SMS_setBGScrollX(stripScroll[stripIdx]);
}

void main (void)
{
  unsigned int ks, pos, room, x;
  signed char dx, speed;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);            /* clear VRAM */

  SMS_loadTiles(background_tiles, 0, background_tiles_size);
  SMS_loadBGPalette(background_palette);

  /* initialize the scroll engine and draw the initial screen */
  GSL_initializeMap(scrolltable, metatiles);
  GSL_positionWindow(0, 0);
  GSL_refreshVDP();

  /* arm the raster chain (the per-frame loop re-arms it each vblank) */
  SMS_setLineInterruptHandler(lineHandler);
  SMS_setLineCounter(STRIP_HEIGHT_LINES - 2);
  SMS_enableLineInterrupt();

  /* hide the leftmost column, where the incoming tiles appear */
  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
  SMS_displayOn();

  for (;;) {
    /* horizontal-only input: the strips are anchored to the top of the
       screen, so this example never scrolls vertically (X is the only
       axis the VDP can change per scanline anyway) */
    ks = SMS_getKeysStatus();
    speed = (ks & PORT_A_KEY_1) ? 8 : 1;
    dx = 0;

    if (ks & PORT_A_KEY_LEFT) {
      pos = GSL_getCurrentX();
      dx = -((pos >= (unsigned int)speed) ? speed : (signed char)pos);
    } else if (ks & PORT_A_KEY_RIGHT) {
      /* stop 8px short of the map's right edge: at the absolute limit the
         engine's incoming-column update reads one metatile column past the
         map width, wrapping to the next map row. Harmless in plain
         GSLib/GSXLib (that column lands beyond the playfield's visible
         edge) but visible in the slower strips - see PARALLAX.md */
      room = GSL_getMapWidthInPixels() - SCREEN_WIDTH - 8 - GSL_getCurrentX();
      dx = (room >= (unsigned int)speed) ? speed : (signed char)room;
    }

    GSL_scroll(dx, 0);

    SMS_waitForVBlank();
    GSL_VBlank();                 /* engine updates + base scroll write */

    /* compute the strip values *now, inside vblank*: the engine has just
       committed this camera position to VRAM, so these are the only
       values the handler may apply to the frame about to render.
       Computing them right after GSL_scroll() (during active display)
       would hand the handler NEXT frame's scroll for THIS frame's
       nametable - a one-frame skew that exposes the incoming column
       when scrolling left (see PARALLAX.md, "synchronization rule") */
    x = GSL_getCurrentX();
    if (ks & PORT_A_KEY_2) {
      /* "flat" mode: identical raster machinery, zero relative offsets
         (handy to A/B the parallax against the plain background) */
      stripScroll[0] = stripScroll[1] = stripScroll[2] = (unsigned char)(0 - x);
    } else {
      stripScroll[0] = (unsigned char)(0 - (x >> 2));   /* far:  1/4  */
      stripScroll[1] = (unsigned char)(0 - (x >> 1));   /* near: 1/2  */
      stripScroll[2] = (unsigned char)(0 - x);          /* playfield  */
    }

    /* the top strip must own the scroll register before line 0 renders
       (GSL_VBlank just wrote the playfield value) */
    INLINE_SMS_setBGScrollX(stripScroll[0]);
    stripIdx = 0;

    /* arm the raster chain. Two-phase trick (see PARALLAX.md): the IRQ +
       handler latency makes a boundary effective ~2 lines after the
       counter underflow, so the FIRST underflow must happen at line
       HEIGHT-2. But the value in reg 10 at each underflow sets the NEXT
       interval (HEIGHT lines -> HEIGHT-1): program HEIGHT-2 while the
       vblank reloads are still active, then HEIGHT-1 once the active
       display has started */
    SMS_setLineCounter(STRIP_HEIGHT_LINES - 2);
    while (SMS_getVCount() >= 32) ;         /* wait for scanline 0 */
    SMS_setLineCounter(STRIP_HEIGHT_LINES - 1);
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"GSXLib","GSXLib parallax example","raster parallax strips over a GSXLib background");
