/* GSLib 8-way scrolling example.
 *
 * A C/SMSlib port of the example included in Psidum's original GSLib
 * repository (https://github.com/sverx/GSLib): use the D-Pad to scroll
 * around a 1024x576 pixels (64x36 metatiles) Phantasy Star inspired map.
 */

#include "SMSlib.h"
#include "GSLib.h"
#include "assets.h"

#define SCREEN_WIDTH    256
#define SCREEN_HEIGHT   192

void main (void)
{
  unsigned int ks;
  signed char dx, dy;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);            /* clear VRAM */

  SMS_loadTiles(background_tiles, 0, background_tiles_size);
  SMS_loadBGPalette(background_palette);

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
    dx = dy = 0;

    if (ks & PORT_A_KEY_LEFT) {
      if (GSL_getCurrentX() > 0)
        dx = -1;
    } else if (ks & PORT_A_KEY_RIGHT) {
      if (GSL_getCurrentX() < GSL_getMapWidthInPixels() - SCREEN_WIDTH)
        dx = 1;
    }

    if (ks & PORT_A_KEY_UP) {
      if (GSL_getCurrentY() > 0)
        dy = -1;
    } else if (ks & PORT_A_KEY_DOWN) {
      if (GSL_getCurrentY() < GSL_getMapHeightInPixels() - SCREEN_HEIGHT)
        dy = 1;
    }

    GSL_scroll(dx, dy);

    SMS_waitForVBlank();
    GSL_VBlank();          /* write the pending updates to the VDP */
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"Psidum/sverx","GSLib scroll example","8-way scrolling example using GSLib");
