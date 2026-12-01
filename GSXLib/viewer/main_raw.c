/* Raw (no metatiles) background viewer - template ROM for editor integration.
 *
 * Same patch contract as the GSXLib viewers (see VIEWER.md), but bank 2
 * holds a *raw tilemap*: a 4-byte header (width, height in tiles, as
 * little-endian words) followed by width*height full 2-byte nametable
 * entries, row-major. Maximum 8190 entries (16380 bytes), e.g. 128x63
 * tiles = 1024x504 pixels. Minimum 32x24 tiles (one screen).
 *
 * The scrolling uses the classic absolute-anchoring technique: map column
 * c lives at nametable column c mod 32, map row r at nametable row r mod
 * 28, and the hardware scroll registers select the window; one incoming
 * column/row is rewritten when an 8px boundary is crossed.
 *
 * Use the D-Pad to scroll around (hold button 1 for 8px/frame turbo).
 * With a strip table (data version 3; the table either version, PARALLAX.md
 * section 5) the screen's strips scroll each their own way (GSXStrips): the
 * window then stays at the top of the map, and 8 px short of its right
 * edge. Linked with crt0_strips (the strips' interrupt dispatch).
 */

#include "SMSlib.h"
#include "GSXStrips.h"

/* bank 3 contents, as seen through slot 2 when bank 3 is mapped */
#define BANK3_DESCRIPTOR    ((const unsigned char *)0x8000)
#define BANK3_BG_PALETTE    ((const void *)0x8010)
#define BANK3_SPR_PALETTE   ((const void *)0x8020)
#define BANK3_TILES         ((const unsigned char *)0x8030)

/* bank 2 contents, as seen through slot 2 when bank 2 is mapped */
#define MAP_HEADER          ((const unsigned char *)0x8000)
#define MAP_ENTRIES         ((const unsigned int *)0x8004)

/* descriptor byte 8 (data version 3) */
#define FLAG_STRIPS         0x01    /* a strip table follows the tiles */
#define FLAG_LOCK_Y         0x02    /* the window stays at the top of the map */

#define SCREEN_WIDTH    256
#define SCREEN_HEIGHT   192
#define STRIPS_MARGIN   8           /* PARALLAX.md section 3 */

unsigned int mapW, mapH;            /* map size, in tiles */
unsigned int x, y;                  /* window position, in map pixels */
unsigned char y224;                 /* y modulo 224 (the nametable height) */
unsigned char strips_answer;        /* GSL_stripsInit's (and for headless checks) */

/* what GSL_stripsInit's answers mean */
static const unsigned char *const strips_errors[] = {
  "", "STRIPS: BAD COUNT", "STRIPS: BAD LINES", "STRIPS: BAD MODE OR FLAG",
  "STRIPS: BAD WAVE", "STRIPS: TOO MANY", "STRIPS: NO CRT0_STRIPS"};

/* the column coming in: read from the map during the active display, written
   in the VBlank in one go - written a tile at a time it ran past the VBlank,
   where a strip's line interrupt would send its tiles elsewhere */
unsigned int column[28];
unsigned char columnX, columnTop, columnRows;

void fatal (const unsigned char *msg)
{
  SMS_autoSetUpTextRenderer();
  SMS_printatXY(2, 10, "GSXLIB VIEWER RAW");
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

/* read map column c, for nametable column c mod 32 (rows of the current
   window, clipped to the map height) - during the active display */
void readColumn (unsigned int c)
{
  unsigned int r = y >> 3;
  const unsigned int *src;
  unsigned char i;

  columnRows = 0;
  if (c >= mapW) return;
  src = MAP_ENTRIES + r * mapW + c;
  for (i = 0; i < 28 && r < mapH; i++, r++, src += mapW)
    column[i] = *src;
  columnRows = i;
  columnX = c & 31;
  columnTop = (y >> 3) % 28;
}

/* write the column read in, in the VBlank: in two runs when it wraps past
   the bottom of the nametable */
void writeColumn (void)
{
  unsigned char first;

  if (!columnRows) return;
  first = 28 - columnTop;
  if (first > columnRows) first = columnRows;
  SMS_loadTileMapArea(columnX, columnTop, column, 1, first);
  if (columnRows > first)
    SMS_loadTileMapArea(columnX, 0, column + first, 1, columnRows - first);
  columnRows = 0;
}

/* write map row r into nametable row r mod 28 (the 32 columns of the
   current window, clipped to the map width) */
void writeRow (unsigned int r)
{
  unsigned int c = (x >> 3) + 1;    /* leftmost column is the hidden one */
  const unsigned int *src;
  unsigned char k, total, chunk;

  if (r >= mapH) return;
  total = 32;
  if (c + 32 > mapW) total = mapW - c;

  src = MAP_ENTRIES + r * mapW + c;
  k = c & 31;
  chunk = 32 - k;
  if (chunk > total) chunk = total;

  SMS_loadTileMapArea(k, r % 28, src, chunk, 1);
  if (total > chunk)
    SMS_loadTileMapArea(0, r % 28, src + chunk, total - chunk, 1);
}

void main (void)
{
  unsigned int ks, pos, room, tiles_size, oldcx, oldcy, r, i, margin;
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
  if (BANK3_DESCRIPTOR[5] != 1)
    fatal("NOT A RAW TILEMAP");

  tiles_size = BANK3_DESCRIPTOR[6] | (BANK3_DESCRIPTOR[7] << 8);
  flags = (BANK3_DESCRIPTOR[4] >= 3) ? BANK3_DESCRIPTOR[8] : 0;

  SMS_loadBGPalette(BANK3_BG_PALETTE);
  SMS_loadSpritePalette(BANK3_SPR_PALETTE);
  SMS_loadTiles(BANK3_TILES, 0, tiles_size);

  /* the strip table after the tiles, set up now, while bank 3 is mapped
     (GSL_stripsInit reads it then only), with the window at x 0: scrolled
     from the line interrupt from the first VBlank on. The playfield alone
     runs nothing */
  if (flags & FLAG_STRIPS) {
    src = BANK3_TILES + tiles_size;
    strips_answer = GSL_stripsInit(src, 0);
    if (strips_answer != GSL_STRIPS_OK)
      fatal(strips_errors[strips_answer]);
    run = stripsRun(src);
  }

  /* from now on the tilemap stays mapped in slot 2 */
  SMS_mapROMBank(2);

  mapW = MAP_HEADER[0] | (MAP_HEADER[1] << 8);
  mapH = MAP_HEADER[2] | (MAP_HEADER[3] << 8);
  if (mapW < 32 || mapH < 24)
    fatal("MAP SMALLER THAN ONE SCREEN");

  /* draw the initial window: rows 0..27, columns 1..32 - the nametable
     slot shared by columns 0 and 32 must hold column 32 from the start
     (column 0 stays behind the hidden-first-column mask) */
  x = y = 0; y224 = 0;
  for (i = 0, r = 0; i < 28; i++, r++) writeRow(r);

  SMS_setBGScrollX(0);
  SMS_setBGScrollY(0);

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
      pos = x;
      dx = -((pos >= (unsigned int)speed) ? speed : (signed char)pos);
    } else if (ks & PORT_A_KEY_RIGHT) {
      room = (mapW << 3) - SCREEN_WIDTH - margin - x;
      if ((int)room < 0) room = 0;
      dx = (room >= (unsigned int)speed) ? speed : (signed char)room;
    }

    if (lockY) {
      /* the strips are rows of the screen: no vertical scroll */
    } else if (ks & PORT_A_KEY_UP) {
      pos = y;
      dy = -((pos >= (unsigned int)speed) ? speed : (signed char)pos);
    } else if (ks & PORT_A_KEY_DOWN) {
      room = (mapH << 3) - SCREEN_HEIGHT - y;
      dy = (room >= (unsigned int)speed) ? speed : (signed char)room;
    }

    oldcx = x >> 3; oldcy = y >> 3;
    x += dx; y += dy;

    y224 += dy;
    if (dy > 0 && y224 >= 224) y224 -= 224;
    if (dy < 0 && y224 >= 224) y224 += 224;    /* wrapped below zero */

    if ((x >> 3) > oldcx) readColumn((x >> 3) + 32);
    else if ((x >> 3) < oldcx) readColumn((x >> 3) + 1);

    GSL_stripsUpdate(x);            /* does nothing without strips */

    SMS_waitForVBlank();

    /* update the scroll registers and the incoming strips */
    SMS_setBGScrollX((unsigned char)(0 - x));
    SMS_setBGScrollY(y224);
    GSL_stripsVBlank();             /* the top strip's scroll, the line interrupt */

    writeColumn();

    if ((y >> 3) > oldcy) writeRow((y >> 3) + 27);
    else if ((y >> 3) < oldcy) writeRow(y >> 3);
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(3,0,"GSXLib","GSXLib background viewer RAW","patchable raw-tilemap preview ROM for editor integration");
