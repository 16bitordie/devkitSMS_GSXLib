/* GSXLib background viewer - template ROM for editor integration.
 *
 * This program never changes: the background data is *patched* into the
 * ROM file by the editor at fixed offsets (no compiler needed at preview
 * time). See VIEWER.md for the patch contract.
 *
 * ROM layout (64 KB):
 *   banks 0-1  viewer code (this program + GSXLib + GSXStrips + SMSlib)
 *   bank 2     metatile definitions (mapped in slot 2 while scrolling)
 *   bank 3     descriptor + BG/sprite palettes + tiles + scrolltable
 *              [+ strip table] (init-only)
 *
 * Use the D-Pad to scroll around (hold button 1 for 8px/frame turbo).
 * With a strip table (data version 3; the table either version, PARALLAX.md
 * section 5) the screen's strips scroll each their own way (GSXStrips): the
 * window then stays at the top of the map, and 8 px short of its right
 * edge. Linked with crt0_strips (the strips' interrupt dispatch).
 */

#include "SMSlib.h"
#include "GSXLib.h"
#include "GSXStrips.h"

#ifndef VIEWER_MT
#define VIEWER_MT 2                 /* metatile size variant, set by the Makefile */
#endif

#define XSTR(s) STR(s)
#define STR(s) #s

/* bank 3 contents, as seen through slot 2 when bank 3 is mapped */
#define BANK3_DESCRIPTOR    ((const unsigned char *)0x8000)
#define BANK3_BG_PALETTE    ((const void *)0x8010)
#define BANK3_SPR_PALETTE   ((const void *)0x8020)
#define BANK3_TILES         ((const unsigned char *)0x8030)

/* bank 2 contents, as seen through slot 2 when bank 2 is mapped */
#define METATILE_DEFS       ((void *)0x8000)

#define SCROLLTABLE_RAM_MAX 4109    /* 13-byte header + up to 4096 map cells */

/* descriptor byte 8 (data version 3) */
#define FLAG_STRIPS         0x01    /* a strip table follows the scrolltable */
#define FLAG_LOCK_Y         0x02    /* the window stays at the top of the map */

#define SCREEN_WIDTH    256
#define SCREEN_HEIGHT   192
#define STRIPS_MARGIN   8           /* PARALLAX.md section 3 */

unsigned char scrolltable_ram[SCROLLTABLE_RAM_MAX];
unsigned char strips_answer;        /* GSL_stripsInit's (and for headless checks) */

/* what GSL_stripsInit's answers mean */
static const unsigned char *const strips_errors[] = {
  "", "STRIPS: BAD COUNT", "STRIPS: BAD LINES", "STRIPS: BAD MODE OR FLAG",
  "STRIPS: BAD WAVE", "STRIPS: TOO MANY", "STRIPS: NO CRT0_STRIPS"};

void fatal (const unsigned char *msg)
{
  SMS_autoSetUpTextRenderer();
  SMS_printatXY(2, 10, "GSXLIB VIEWER MT" XSTR(VIEWER_MT));
  SMS_printatXY(2, 12, msg);
  for (;;) ;
}

/* the strips run: there is a strip below the playfield's, or the
   playfield's has a value a line (a gradient or a wave, version 2) */
unsigned char stripsRun (const unsigned char *t)
{
  if (t[0] != GSL_STRIPS_V2) return t[0] > 1;
  return t[1] > 1 || (t[3] & (GSL_STRIP_GRADIENT | GSL_STRIP_WAVE));
}

void main (void)
{
  unsigned int ks, pos, room, tiles_size, st_size, i, margin;
  unsigned char flags, lockY, run = 0;
  signed char dx, dy, speed;
  const unsigned char *src;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);            /* clear VRAM */

  /* map the init-only data bank and validate the descriptor */
  SMS_mapROMBank(3);

  if (BANK3_DESCRIPTOR[0] != 'G' || BANK3_DESCRIPTOR[1] != 'S' ||
      BANK3_DESCRIPTOR[2] != 'X' || BANK3_DESCRIPTOR[3] != 'V')
    fatal("NO DATA - PATCH THIS ROM");
  if (BANK3_DESCRIPTOR[4] != 2 && BANK3_DESCRIPTOR[4] != 3)
    fatal("UNSUPPORTED DATA VERSION");
  if (BANK3_DESCRIPTOR[5] != VIEWER_MT)
    fatal("METATILE SIZE MISMATCH");

  tiles_size = BANK3_DESCRIPTOR[6] | (BANK3_DESCRIPTOR[7] << 8);
  flags = (BANK3_DESCRIPTOR[4] >= 3) ? BANK3_DESCRIPTOR[8] : 0;

  SMS_loadBGPalette(BANK3_BG_PALETTE);
  SMS_loadSpritePalette(BANK3_SPR_PALETTE);
  SMS_loadTiles(BANK3_TILES, 0, tiles_size);

  /* copy the scrolltable to RAM (it is self-describing: 13-byte header
     whose first word is the map body size) */
  src = BANK3_TILES + tiles_size;
  st_size = (src[0] | (src[1] << 8)) + 13;
  if (st_size > SCROLLTABLE_RAM_MAX)
    fatal("SCROLLTABLE TOO BIG");
  for (i = 0; i < st_size; i++) scrolltable_ram[i] = src[i];

  /* and the strip table after it, set up now, while bank 3 is mapped
     (GSL_stripsInit reads it then only), with the window at x 0: scrolled
     from the line interrupt from the first VBlank on. The playfield alone
     runs nothing */
  if (flags & FLAG_STRIPS) {
    src += st_size;
    strips_answer = GSL_stripsInit(src, 0);
    if (strips_answer != GSL_STRIPS_OK)
      fatal(strips_errors[strips_answer]);
    run = stripsRun(src);
  }

  /* from now on the metatile definitions stay mapped in slot 2 */
  SMS_mapROMBank(2);

  GSL_initializeMap(scrolltable_ram, METATILE_DEFS);
  GSL_positionWindow(0, 0);
  GSL_refreshVDP();

  margin = run ? STRIPS_MARGIN : 0;
  lockY = run || (flags & FLAG_LOCK_Y);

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
      room = GSL_getMapWidthInPixels() - SCREEN_WIDTH - margin - GSL_getCurrentX();
      if ((int)room < 0) room = 0;
      dx = (room >= (unsigned int)speed) ? speed : (signed char)room;
    }

    if (lockY) {
      /* the strips are rows of the screen: no vertical scroll */
    } else if (ks & PORT_A_KEY_UP) {
      pos = GSL_getCurrentY();
      dy = -((pos >= (unsigned int)speed) ? speed : (signed char)pos);
    } else if (ks & PORT_A_KEY_DOWN) {
      room = GSL_getMapHeightInPixels() - SCREEN_HEIGHT - GSL_getCurrentY();
      dy = (room >= (unsigned int)speed) ? speed : (signed char)room;
    }

    GSL_scroll(dx, dy);
    GSL_stripsUpdate(GSL_getCurrentX());   /* does nothing without strips */

    SMS_waitForVBlank();
    GSL_VBlank();                  /* write the pending updates to the VDP */
    GSL_stripsVBlank();            /* the top strip's scroll, the line interrupt */
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(3,0,"GSXLib","GSXLib background viewer MT" XSTR(VIEWER_MT),"patchable background preview ROM for editor integration");
