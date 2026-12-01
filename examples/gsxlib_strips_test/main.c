/* GSXStrips test: the strips runtime over a set of strip tables.
 *
 * A checking ROM for GSXStrips (GSXLib/src/GSXStrips.c): version 1 tables
 * and version 2 ones - strips on any line, gradients in each mode, waves, a
 * value every line or every 2 - over a plain pattern of bars, with the
 * window's x on a fixed script (steps, stops, reversals, jumps) so that a
 * headless run can model every frame. GSXStrips needs no map: it only takes
 * the window's x, so this ROM writes the name table once and moves nothing
 * but the strips.
 *
 * Controls: button 1 the next table, button 2 the camera scripted or on
 * Left/Right. The table's number, and GSL_stripsInit's answer if it
 * refused it, show top left (sprites: they don't scroll).
 */

#include "SMSlib.h"
#include "GSXStrips.h"

#define BAR_TILE      96          /* after the font's 96 */
#define MARK_TILE     97
#define FONT_SPRITES  0           /* the font again, in the sprites' tiles */

extern const unsigned char devkitSMS_font__tiles__1bpp[768];

/* ---- the tables ----------------------------------------------------------- */

#define W(v)  ((v) & 0xFF), (((v) >> 8) & 0xFF)

/* v1: the playfield under three bands of sky, each slower (ONIKIRI's) */
static const unsigned char t_v1[] = {4,
  0, 0, W(0x0033),
  2, 0, W(0x0066),
  4, 0, W(0x009A),
  6, 0, W(0x0100)};

/* v1 with the other two modes: drifting clouds, and some over the stage */
static const unsigned char t_v1modes[] = {4,
  0, 1, W(0x0080),
  3, 2, W(-0x0040),
  5, 1, W(-0x0120),
  9, 0, W(0x0100)};

/* v2 slices: strips on odd lines, one on line 1 (the chain's first on line
   0), close ones, one in the middle of the playfield, and a gradient one
   line tall (one value: its top line's) */
static const unsigned char t_slices[] = {GSL_STRIPS_V2, 8,
  0, 0, W(0x0040),
  1, 0, W(0x0080),
  2, 1, W(0x0100),
  5, 2, W(0x0030),
  9, 0, W(0x00C0),
  50, GSL_STRIP_GRADIENT | 0, W(0x0100), W(0x0300),
  51, 1, W(-0x0200),
  100, 0, W(0x0100)};

/* a sky gradient with the camera, 1/8 at the top to 1:1 (the stage) */
static const unsigned char t_gradCam[] = {GSL_STRIPS_V2, 3,
  0, 0, W(0x0010),
  16, GSL_STRIP_GRADIENT | 0, W(0x0020), W(0x0100),
  80, 0, W(0x0100)};

/* flow: lines drifting on their own, fast to slow, a value every 2 lines */
static const unsigned char t_gradOwn[] = {GSL_STRIPS_V2, 3,
  0, 0, W(0x0100),
  40, GSL_STRIP_GRADIENT | GSL_STRIP_HALF | 1, W(0x0200), W(0x0020),
  104, 0, W(0x0100)};

/* over the stage: a gradient of drifts ending still (the stage), with a
   wave on it */
static const unsigned char t_gradStage[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  120, GSL_STRIP_GRADIENT | GSL_STRIP_WAVE | 2, W(-0x0180), W(0x0000), 3, 24, W(0x0040)};

/* water: the stage's speed with a wave to the bottom of the screen */
static const unsigned char t_wave[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  136, GSL_STRIP_WAVE | 0, W(0x0100), 4, 32, W(-0x0060)};

/* a gradient from line 0, a value every 2 lines: the chain's first dummy on
   line 0, before the line 1 interrupt */
static const unsigned char t_topHalf[] = {GSL_STRIPS_V2, 2,
  0, GSL_STRIP_GRADIENT | GSL_STRIP_HALF | 0, W(0x0000), W(0x0100),
  64, 0, W(0x0100)};

/* a strip on line 1 and the next on 10: the chain's second, on line 1, a
   dummy after its first */
static const unsigned char t_line1[] = {GSL_STRIPS_V2, 3,
  0, 0, W(0x0080),
  1, 1, W(0x0100),
  10, 0, W(0x0100)};

/* everything at once: slices, two waves, gradients both ways, both rates */
static const unsigned char t_all[] = {GSL_STRIPS_V2, 7,
  0, GSL_STRIP_GRADIENT | 0, W(0x0008), W(0x0040),
  24, GSL_STRIP_WAVE | GSL_STRIP_HALF | 1, W(0x0040), 2, 16, W(0x0020),
  40, 2, W(0x0050),
  41, GSL_STRIP_GRADIENT | 0, W(0x0060), W(0x0100),
  90, 0, W(0x0100),
  150, GSL_STRIP_GRADIENT | GSL_STRIP_WAVE | 0, W(0x0100), W(0x0180), 5, 40, W(0x0080),
  190, 1, W(0x0300)};

/* the most a table holds: 16 strips, 8 of them gradients (each mode, speeds
   rising and falling, past 0, one every 2 lines), a wave of the most
   amplitude and the least wavelength, a strip on the last line */
static const unsigned char t_most[] = {GSL_STRIPS_V2, 16,
  0, 0, W(0x0100),
  10, GSL_STRIP_GRADIENT | 0, W(0x0100), W(0x0010),
  12, GSL_STRIP_GRADIENT | 0, W(0x0040), W(0x0300),
  14, GSL_STRIP_GRADIENT | 1, W(0x0180), W(-0x0100),
  16, GSL_STRIP_GRADIENT | 1, W(-0x0040), W(0x0040),
  18, GSL_STRIP_GRADIENT | 2, W(0x0020), W(-0x0200),
  20, GSL_STRIP_GRADIENT | GSL_STRIP_HALF | 0, W(0x0200), W(-0x0100),
  24, GSL_STRIP_GRADIENT | 2, W(-0x0300), W(0x0000),
  26, GSL_STRIP_GRADIENT | 0, W(0x0800), W(-0x0800),
  28, 1, W(0x0050),
  100, GSL_STRIP_WAVE | 0, W(0x0100), 31, 2, W(0x0100),
  110, 2, W(-0x0080),
  150, 0, W(0x00C0),
  151, 1, W(0x0030),
  152, 0, W(0x0100),
  191, 1, W(-0x0400)};

/* refused, too many: interrupts (a value every line on 140 lines), waves
   (three), gradients (nine) */
static const unsigned char t_tooMany[] = {GSL_STRIPS_V2, 2,
  0, GSL_STRIP_GRADIENT | 0, W(0x0040), W(0x0100),
  140, 0, W(0x0100)};
static const unsigned char t_waves3[] = {GSL_STRIPS_V2, 4,
  0, 0, W(0x0100),
  50, GSL_STRIP_WAVE, W(0x0100), 4, 16, W(0x0010),
  60, GSL_STRIP_WAVE, W(0x0100), 4, 16, W(0x0010),
  70, GSL_STRIP_WAVE, W(0x0100), 4, 16, W(0x0010)};
static const unsigned char t_grads9[] = {GSL_STRIPS_V2, 11,
  0, 0, W(0x0100),
  10, GSL_STRIP_GRADIENT, W(0x0100), W(0x0200),
  12, GSL_STRIP_GRADIENT, W(0x0100), W(0x0200),
  14, GSL_STRIP_GRADIENT, W(0x0100), W(0x0200),
  16, GSL_STRIP_GRADIENT, W(0x0100), W(0x0200),
  18, GSL_STRIP_GRADIENT, W(0x0100), W(0x0200),
  20, GSL_STRIP_GRADIENT, W(0x0100), W(0x0200),
  22, GSL_STRIP_GRADIENT, W(0x0100), W(0x0200),
  24, GSL_STRIP_GRADIENT, W(0x0100), W(0x0200),
  26, GSL_STRIP_GRADIENT, W(0x0100), W(0x0200),
  28, 0, W(0x0100)};

/* refused, the lines: not ascending, not from line 0, past the screen
   (version 1: row 24; version 2: line 192) */
static const unsigned char t_badLines[] = {GSL_STRIPS_V2, 3,
  0, 0, W(0x0100),
  20, 0, W(0x0100),
  20, 0, W(0x0080)};
static const unsigned char t_notTop[] = {GSL_STRIPS_V2, 2,
  1, 0, W(0x0100),
  50, 0, W(0x0100)};
static const unsigned char t_row24[] = {2,
  0, 0, W(0x0100),
  24, 0, W(0x0100)};
static const unsigned char t_line192[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  192, 0, W(0x0100)};

/* refused, the flags: mode 3, one there is none of, version 2's in a
   version 1 table */
static const unsigned char t_mode3[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  50, 3, W(0x0100)};
static const unsigned char t_badFlag[] = {GSL_STRIPS_V2, 1,
  0, 0x20, W(0x0100)};
static const unsigned char t_v1flag[] = {1,
  0, GSL_STRIP_GRADIENT, W(0x0100)};

/* refused, the count: none, 9 in version 1, 17 */
static const unsigned char t_none[] = {GSL_STRIPS_V2, 0};
static const unsigned char t_v1nine[] = {9};
static const unsigned char t_v2seventeen[] = {GSL_STRIPS_V2, 17};

/* refused, a wave: no amplitude, 32 px, a wavelength of 1 line */
static const unsigned char t_badWave[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  50, GSL_STRIP_WAVE, W(0x0100), 0, 16, W(0x0010)};
static const unsigned char t_bigWave[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  50, GSL_STRIP_WAVE, W(0x0100), 32, 16, W(0x0010)};
static const unsigned char t_shortWave[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  50, GSL_STRIP_WAVE, W(0x0100), 4, 1, W(0x0010)};

/* the playfield alone: nothing to run */
static const unsigned char t_alone[] = {1, 0, 0, W(0x0100)};

const unsigned char *const tables[] = {
  t_v1, t_v1modes, t_slices, t_gradCam, t_gradOwn, t_gradStage, t_wave,
  t_topHalf, t_line1, t_all, t_most,
  t_tooMany, t_waves3, t_grads9, t_badLines, t_notTop, t_row24, t_line192,
  t_mode3, t_badFlag, t_v1flag, t_none, t_v1nine, t_v2seventeen,
  t_badWave, t_bigWave, t_shortWave, t_alone};
#define TABLES (sizeof(tables) / sizeof(tables[0]))

/* ---- state (global, for headless checks) -------------------------------- */

unsigned char sel;                /* the table running */
unsigned char answer;             /* GSL_stripsInit's for it */
unsigned char manual;             /* the camera on the pad */
unsigned char poked;              /* sel changed from outside */
unsigned int camX = 40000;        /* the window's x: past 32767, so init's move is too */
unsigned int scriptT;             /* frames into the camera's script */

/* the camera's script, a frame at a time: steps both ways, stops, the most
   a step can be, and jumps */
static void moveCamera (void)
{
  unsigned int t = scriptT++;
  if (scriptT == 400) scriptT = 0;
  if (t < 60) camX += 2;
  else if (t < 120) camX -= 3;
  else if (t < 150) ;                       /* still */
  else if (t == 150) camX += 200;           /* a jump */
  else if (t < 180) camX += 8;
  else if (t < 210) camX -= 8;
  else if (t == 210) camX -= 157;           /* a jump back */
  else if (t < 260) camX += 1;
  else if (t < 300) ;                       /* still */
  else if (t == 300) camX -= 35000;         /* a jump of more than 32767 */
  else if (t < 340) camX -= 5;
  else if (t == 399) camX += 35000;         /* and back */
  else camX += 7;
}

static void start (void)
{
  answer = GSL_stripsInit(tables[sel], camX);
}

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
}

/* bars, 4 px light and 4 dark; every fourth tile a red mark: 32 px apart */
static void loadTiles (void)
{
  unsigned char tile[32], y;
  for (y = 0; y != 8; ++y) {
    tile[y * 4] = 0xF0;             /* colour 1: the bars */
    tile[y * 4 + 1] = 0x0F;         /* colour 2: the gaps */
    tile[y * 4 + 2] = 0;
    tile[y * 4 + 3] = 0;
  }
  SMS_loadTiles(tile, BAR_TILE, 32);
  for (y = 0; y != 8; ++y) {
    tile[y * 4] = 0x00;
    tile[y * 4 + 1] = 0x0F;
    tile[y * 4 + 2] = 0xF0;         /* colour 4: the mark */
    tile[y * 4 + 3] = 0;
  }
  SMS_loadTiles(tile, MARK_TILE, 32);
}

void main (void)
{
  unsigned int kp, ks, i;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);
  SMS_autoSetUpTextRenderer();
  SMS_displayOff();
  SMS_load1bppTiles(devkitSMS_font__tiles__1bpp, 256 + FONT_SPRITES, sizeof(devkitSMS_font__tiles__1bpp), 0, 1);
  SMS_setBGPaletteColor(1, RGB(3, 3, 3));
  SMS_setBGPaletteColor(2, RGB(0, 0, 2));
  SMS_setBGPaletteColor(4, RGB(3, 0, 0));
  SMS_setSpritePaletteColor(1, RGB(3, 3, 0));
  loadTiles();
  SMS_setNextTileatXY(0, 0);
  for (i = 0; i != 32 * 24; ++i)
    SMS_setTile((i & 3) ? BAR_TILE : MARK_TILE);
  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);

  start();
  drawLabel();
  SMS_displayOn();

  for (;;) {
    /* the frame: the window's x, and the strips moved on to it */
    if (!manual) {
      moveCamera();
    } else {
      ks = SMS_getKeysStatus();
      if (ks & PORT_A_KEY_LEFT) camX -= (ks & PORT_A_KEY_UP) ? 8 : 1;
      if (ks & PORT_A_KEY_RIGHT) camX += (ks & PORT_A_KEY_UP) ? 8 : 1;
    }
    GSL_stripsUpdate(camX);

    SMS_waitForVBlank();
    SMS_copySpritestoSAT();
    GSL_stripsVBlank();

    kp = SMS_getKeysPressed();
    if (kp & PORT_A_KEY_2) manual ^= 1;
    if ((kp & PORT_A_KEY_1) || poked) {
      if (!poked) sel = (sel + 1) % TABLES;
      poked = 0;
      start();
      drawLabel();
    }
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"GSXLib","GSXStrips test","the strips runtime over v1 and v2 strip tables, a scripted camera");
