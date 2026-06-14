/* GSXLib 8-way scrolling example / test bench.
 *
 * The same program builds against the three GSXLib variants (2x2, 4x4
 * and 8x8 metatiles) by linking the matching GSXLib_MTn.rel and map_mtn.c
 * data file - this source does not change at all. The three ROMs must
 * show a pixel-identical background: the map data is derived from the
 * same source map (see derive_maps.py).
 *
 * Use the D-Pad to scroll around (hold button 1 for 8px/frame turbo).
 *
 * The border shows the engine cost as raster bands, so the three
 * variants can be compared on an emulator with raster visualization
 * (e.g. Emulicious):
 *   red band  = GSL_scroll()  (active display part)
 *   blue band = GSL_VBlank()  (VRAM update part)
 */

#include "SMSlib.h"
#include "GSXLib.h"
#include "assets.h"

#define SCREEN_WIDTH    256
#define SCREEN_HEIGHT   192

#define COLOR_IDLE      0       /* sprite palette entries used for the border */
#define COLOR_SCROLL    1
#define COLOR_VBLANK    2

void main (void)
{
  unsigned int ks, pos, room;
  signed char dx, dy, speed;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);            /* clear VRAM */

  SMS_loadTiles(background_tiles, 0, background_tiles_size);
  SMS_loadBGPalette(background_palette);

  /* border band colors (the backdrop uses the sprite palette) */
  SMS_setSpritePaletteColor(COLOR_IDLE, 0x00);     /* black */
  SMS_setSpritePaletteColor(COLOR_SCROLL, 0x03);   /* red */
  SMS_setSpritePaletteColor(COLOR_VBLANK, 0x30);   /* blue */
  SMS_setBackdropColor(COLOR_IDLE);

  /* initialize the scroll engine and draw the initial screen */
  GSL_initializeMap(scrolltable, metatiles);
  GSL_positionWindow(0, 0);
  GSL_refreshVDP();

  /* hide the leftmost column, where the incoming tiles appear */
  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
  SMS_displayOn();

  for (;;) {
    /* active display: read input and decide how much to scroll,
       keeping the window inside the map boundaries */
    ks = SMS_getKeysStatus();
    speed = (ks & PORT_A_KEY_1) ? 8 : 1;
    dx = dy = 0;

    if (ks & PORT_A_KEY_LEFT) {
      pos = GSL_getCurrentX();
      dx = -((pos >= (unsigned int)speed) ? speed : (signed char)pos);
    } else if (ks & PORT_A_KEY_RIGHT) {
      room = GSL_getMapWidthInPixels() - SCREEN_WIDTH - GSL_getCurrentX();
      dx = (room >= (unsigned int)speed) ? speed : (signed char)room;
    }

    if (ks & PORT_A_KEY_UP) {
      pos = GSL_getCurrentY();
      dy = -((pos >= (unsigned int)speed) ? speed : (signed char)pos);
    } else if (ks & PORT_A_KEY_DOWN) {
      room = GSL_getMapHeightInPixels() - SCREEN_HEIGHT - GSL_getCurrentY();
      dy = (room >= (unsigned int)speed) ? speed : (signed char)room;
    }

    SMS_setBackdropColor(COLOR_SCROLL);
    GSL_scroll(dx, dy);
    SMS_setBackdropColor(COLOR_IDLE);

    SMS_waitForVBlank();

    SMS_setBackdropColor(COLOR_VBLANK);
    GSL_VBlank();                  /* write the pending updates to the VDP */
    SMS_setBackdropColor(COLOR_IDLE);
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"sverx/Psidum","GSXLib scroll example","8-way scrolling test bench for GSXLib metatile variants");
