/* GSXAnim test: the animation runtime over a set of animation tables.
 *
 * A checking ROM for GSXAnim (GSXLib/src/GSXAnim.c): the tables of
 * check/tables.py (tables.c) - loops, ping-pong, once, delays, animations the
 * game launches, budgets the tiles don't fit in, the most a table holds, and
 * the tables GSL_animInit must refuse - over a screen of tiles 0-447, so that
 * a headless run can check VRAM and CRAM after every VBlank (check/check.py,
 * against check/model.py).
 *
 * Controls: button 1 the next table, button 2 launches the table's
 * animations one by one. The table's number, and GSL_animInit's answer if it
 * refused it, show top left (sprites).
 */

#include "SMSlib.h"
#include "GSXAnim.h"
#include "tables.h"

#define FONT_SPRITES  0             /* the font, in the sprites' tiles (256 on) */
#define BASE_TILES    448           /* the tiles below the name table */

extern const unsigned char devkitSMS_font__tiles__1bpp[768];

/* what the check pokes */
unsigned char sel;                  /* the table */
unsigned char poked;                /* nonzero: table sel from the next frame */
unsigned char budget;               /* the tiles a VBlank writes at the most */
unsigned char launch;               /* an animation to launch this frame, or 0xFF */

/* what it reads */
unsigned char answer;               /* what GSL_animInit answered */
unsigned char waiting;              /* what GSL_animVBlank answered */

static unsigned char nextLaunch;    /* button 2's */

/* marks for the check: a frame, after its VBlank's writes; a table set up;
   a frame's update done. Assembly, so that SDCC keeps the calls (it drops
   calls to empty C functions it can see) */
void frame (void) __naked { __asm ret __endasm; }
void started (void) __naked { __asm ret __endasm; }
void updated (void) __naked { __asm ret __endasm; }

static void drawLabel (void)
{
  unsigned char x = 8;
  SMS_initSprites();
  SMS_addSprite(x, 4, FONT_SPRITES + 'T' - 32);
  x += 8;
  SMS_addSprite(x, 4, FONT_SPRITES + '0' - 32 + sel / 10);
  x += 8;
  SMS_addSprite(x, 4, FONT_SPRITES + '0' - 32 + sel % 10);
  if (answer) {
    x += 16;
    SMS_addSprite(x, 4, FONT_SPRITES + 'E' - 32);
    x += 8;
    SMS_addSprite(x, 4, FONT_SPRITES + '0' - 32 + answer);
  }
  SMS_copySpritestoSAT();
}

/* every background tile below the name table a pattern of its own, and the
   font in the sprites' tiles: what an animation wrote over before, back */
static void loadTiles (void)
{
  unsigned char tile[32], k;
  unsigned int n;
  for (n = 0; n != BASE_TILES; ++n) {
    for (k = 0; k != 32; ++k)
      tile[k] = (unsigned char)(n * 5 + k * 3) ^ (unsigned char)(n >> 2);
    SMS_loadTiles(tile, n, 32);
  }
  SMS_load1bppTiles(devkitSMS_font__tiles__1bpp, 256 + FONT_SPRITES, sizeof(devkitSMS_font__tiles__1bpp), 0, 1);
}

static void loadPalette (void)
{
  unsigned char i;
  for (i = 0; i != 16; ++i) {
    SMS_setBGPaletteColor(i, (unsigned char)(i * 4 + 3) & 0x3F);
    SMS_setSpritePaletteColor(i, (unsigned char)(i * 3 + 1) & 0x3F);
  }
  SMS_setSpritePaletteColor(1, RGB(3, 3, 0));
}

static void start (void)
{
  loadTiles();
  loadPalette();
  answer = GSL_animInit(tables[sel], firstTiles[sel]);
  nextLaunch = 0;
  drawLabel();
  started();
}

void main (void)
{
  unsigned int kp, i;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);
  SMS_setNextTileatXY(0, 0);
  for (i = 0; i != 32 * 24; ++i)
    SMS_setTile(i % BASE_TILES);
  sel = 0;
  poked = 0;
  budget = 255;
  launch = 0xFF;
  start();
  SMS_displayOn();

  for (;;) {
    SMS_waitForVBlank();
    waiting = GSL_animVBlank(budget);
    frame();

    kp = SMS_getKeysPressed();
    if ((kp & PORT_A_KEY_1) || poked) {
      if (!poked)
        sel = (sel + 1) % TABLES;
      poked = 0;
      SMS_displayOff();
      start();
      SMS_displayOn();
      continue;
    }
    if (kp & PORT_A_KEY_2)
      GSL_animLaunch(nextLaunch++);
    if (launch != 0xFF) {
      GSL_animLaunch(launch);
      launch = 0xFF;
    }
    GSL_animUpdate();
    updated();
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"GSXLib","GSXAnim test","the animation runtime over a set of animation tables");
