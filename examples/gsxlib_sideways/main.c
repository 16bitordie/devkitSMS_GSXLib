/* GSXLib sideways-only example: a stage one screen tall.
 *
 * The sideways-only modules (GSXLib_MTn_H.rel) keep the window at y 0 and
 * bring in columns of the screen's 24 rows, so a map one screen (192 px)
 * tall needs no padding. The map is the gsxlib_scroll example's, cut to
 * its top 192 px: copied to RAM at startup with its header saying so (a
 * game would export it one screen tall). The same program builds against
 * the three metatile sizes.
 *
 * Built with FULL_ENGINE, it runs the full module (GSXLib_MTn.rel) on the
 * same map padded to that module's minimum height by repeating its last
 * row: the reference check/check.py compares the sideways-only build
 * with, frame by frame.
 *
 * D-Pad left/right to scroll (hold button 1 for 8px/frame turbo), button 2
 * to jump 251px on, the screen redrawn with the display off.
 *
 * The border shows the engine cost as raster bands, as in gsxlib_scroll:
 *   red band  = GSL_scroll()  (active display part)
 *   blue band = GSL_VBlank()  (VRAM update part)
 */

#include <string.h>
#include "SMSlib.h"
#include "GSXLib.h"
#include "assets.h"

#define SCREEN_WIDTH    256
#define SCREEN_HEIGHT   192
#define HEADER_SIZE     13      /* the scrolltable's header (FORMATS.md) */
#define JUMP            251

#define COLOR_IDLE      0       /* sprite palette entries used for the border */
#define COLOR_SCROLL    1
#define COLOR_VBLANK    2

/* the map in RAM: the most it holds is MT2's 64 metatiles by 14 rows (padded) */
unsigned char map[HEADER_SIZE + 64 * 14];

unsigned int keys, pressed;

static unsigned int word (const unsigned char *p)
{
  return p[0] | (p[1] << 8);
}

static void setWord (unsigned char *p, unsigned int v)
{
  p[0] = v & 0xFF;
  p[1] = v >> 8;
}

/* the example's map, its top 192 px, into map[]: for the full module,
   padded to its minimum height (224 px, 256 with 64 px metatiles) */
static void cutMap (void)
{
  unsigned int width = word(scrolltable + 2);
  unsigned int pixels = word(scrolltable + 8) / word(scrolltable + 4);
  unsigned char rows = SCREEN_HEIGHT / pixels;
  unsigned char total = rows;
  unsigned char r;

#ifdef FULL_ENGINE
  total = (pixels == 64) ? 4 : 224 / pixels;
#endif
  memcpy(map, scrolltable, HEADER_SIZE + width * rows);
  for (r = rows; r < total; r++)
    memcpy(map + HEADER_SIZE + width * r, map + HEADER_SIZE + width * (rows - 1), width);
  setWord(map + 0, width * total);              /* ScrolltableSize */
  setWord(map + 4, total);                      /* HeightInMetatiles */
  setWord(map + 8, total * pixels);             /* HeightInPixels */
}

/* the pad, once a main-loop round; pressed is what went down since the
   last round, however many VBlanks a redraw took (check/check.py runs
   this on ONIKIRI's smsprof, which counts frames from the main loop's
   calls of Input_update, and feeds the pad round by round) */
void Input_update (void)
{
  unsigned int previous = keys;

  keys = SMS_getKeysStatus();
  pressed = keys & ~previous;
}

/* the window at x, and the whole screen drawn afresh */
static void jumpTo (unsigned int x)
{
  SMS_displayOff();
  GSL_positionWindow(x, 0);
  GSL_refreshVDP();
  SMS_displayOn();
}

void main (void)
{
  unsigned int pos, room;
  signed char dx, speed;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);            /* clear VRAM */

  SMS_loadTiles(background_tiles, 0, background_tiles_size);
  SMS_loadBGPalette(background_palette);

  /* border band colors (the backdrop uses the sprite palette) */
  SMS_setSpritePaletteColor(COLOR_IDLE, 0x00);     /* black */
  SMS_setSpritePaletteColor(COLOR_SCROLL, 0x03);   /* red */
  SMS_setSpritePaletteColor(COLOR_VBLANK, 0x30);   /* blue */
  SMS_setBackdropColor(COLOR_IDLE);

  /* the one-screen map, and the engine on it */
  cutMap();
  GSL_initializeMap(map, metatiles);

  /* hide the leftmost column, where the incoming tiles appear */
  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
  jumpTo(0);

  for (;;) {
    /* active display: read input and decide how much to scroll,
       keeping the window inside the map */
    Input_update();
    speed = (keys & PORT_A_KEY_1) ? 8 : 1;
    dx = 0;

    /* (from the engine's getters, as gsxlib_scroll does: SDCC 4.5.24
       compiled a subtraction of two globals of this program wrong here,
       reading one through a pointer it had just overwritten) */
    if (pressed & PORT_A_KEY_2) {
      room = GSL_getMapWidthInPixels() - SCREEN_WIDTH;
      jumpTo((GSL_getCurrentX() + JUMP) % (room + 1));
    } else if (keys & PORT_A_KEY_LEFT) {
      pos = GSL_getCurrentX();
      dx = -((pos >= (unsigned int)speed) ? speed : (signed char)pos);
    } else if (keys & PORT_A_KEY_RIGHT) {
      room = GSL_getMapWidthInPixels() - SCREEN_WIDTH - GSL_getCurrentX();
      dx = (room >= (unsigned int)speed) ? speed : (signed char)room;
    }

    SMS_setBackdropColor(COLOR_SCROLL);
    GSL_scroll(dx, 0);
    SMS_setBackdropColor(COLOR_IDLE);

    SMS_waitForVBlank();

    SMS_setBackdropColor(COLOR_VBLANK);
    GSL_VBlank();                  /* write the pending updates to the VDP */
    SMS_setBackdropColor(COLOR_IDLE);
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"GSXLib","GSXLib sideways example","GSXLib's sideways-only modules on a stage one screen tall");
