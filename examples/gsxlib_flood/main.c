/* GSXLib strips with colours of their own: a stage that floods.
 *
 * One screen, one map, one palette - and six strips of GSXStrips over it
 * (PARALLAX.md section 7), each with the colours it changes:
 *
 *   0  the top of the sky    1/8 of the stage's speed
 *   1  purple sky            1/4    two colours change
 *   2  pink sky              1/2    two colours
 *   3  the aqueduct          1:1    two colours
 *   4  foam                  1:1    six colours, all white, on two lines
 *   5  the water             1:1    six colours and the sprites' three, on
 *                                   three lines, and a wave
 *
 * The first three are parallax bands; the last three are the playfield, cut
 * in zones that move with it. The water comes up and goes down with
 * GSL_stripsMove: foam and water together, two lines apart. Its tiles are the
 * aqueduct's own, and the sprites' colours change with it on the same line:
 * what is under water looks it, crates half and half. GSL_stripsSetColor
 * makes the foam and the water glint.
 *
 * Left/Right walk the stage, and Up/Down bring the water up and down (till
 * then it comes and goes by itself). Button 2: the wave on every other line,
 * on every line, or none. Button 1, held: the main loop takes three frames
 * for each - the strips and their colours must stay as steady as ever.
 */

#include "SMSlib.h"
#include "GSXLib.h"
#include "GSXStrips.h"
#include "stage.h"

#define W(v)            ((v) & 0xFF), (((v) >> 8) & 0xFF)

#define SCREEN_WIDTH    256
#define MARGIN          8           /* PARALLAX.md section 3 */
#define SPEED           2           /* px a frame */

/* the strips the game moves and colours */
#define FOAM            4
#define WATER           5
#define LEVEL           150         /* the foam's first line, in the tables */
#define LEVEL_WATER     152         /* and the water's, two lines below */
#define LEVEL_TOP       84
#define LEVEL_BOTTOM    186         /* the water's three lines of colours still fit */

#define CRATE_LOWEST    160         /* a crate on the stage's floor */
#define FISH_LOWEST     166         /* no water for a fish below it */

/* the palettes at the top of the screen: the sky's two colours (1, 2), the
   stage's four (3 to 6), the sprites' three (17 to 19) */
static const unsigned char bg_palette[16] = {0x00, 0x10, 0x21, 0x2F, 0x1A, 0x06, 0x08};
static const unsigned char sprite_palette[16] = {0x00, 0x1B, 0x06, 0x01};

/* the strips, but for the water's wave. The top one's colours are those of the
   palettes that the others change: what every VBlank puts back */
#define STRIPS(water, wave) {GSL_STRIPS_V2, 6, \
    0, GSL_STRIP_COLORS | 0, W(0x0020), 3, 1, 0x10, 0x21, 0x2F, 4, 0x1A, 0x06, 0x08, 17, 0x1B, 0x06, 0x01, \
    24, GSL_STRIP_COLORS | 0, W(0x0040), 1, GSL_COLORS_TWO | 1, 0x21, 0x26, 0x2F, \
    48, GSL_STRIP_COLORS | 0, W(0x0080), 1, GSL_COLORS_TWO | 1, 0x26, 0x2B, 0x2F, \
    72, GSL_STRIP_COLORS | 0, W(0x0100), 1, GSL_COLORS_TWO | 1, 0x1B, 0x07, 0x2F, \
    LEVEL, GSL_STRIP_COLORS | 0, W(0x0100), 2, 1, 0x3F, 0x3F, 0x3F, 4, 0x3F, 0x3F, 0x3F, \
    LEVEL_WATER, GSL_STRIP_COLORS | (water) | 0, W(0x0100) wave, \
      3, 1, 0x34, 0x20, 0x39, 4, 0x24, 0x10, 0x28, 17, 0x39, 0x24, 0x10}
#define WAVE            , 2, 24, W(0x0040)          /* 2 px, 24 lines, a quarter of a line a frame */

static const unsigned char strips_half[] = STRIPS(GSL_STRIP_WAVE | GSL_STRIP_HALF, WAVE);
static const unsigned char strips_every[] = STRIPS(GSL_STRIP_WAVE, WAVE);
static const unsigned char strips_still[] = STRIPS(0, );
static const unsigned char *const tables[] = {strips_half, strips_every, strips_still};
#define TABLES          3

/* what glints: the foam over the sky behind the arches, and the light edges of
   the stones under water */
static const unsigned char glint_foam[4] = {0x3F, 0x3F, 0x3E, 0x3E};
static const unsigned char glint_water[8] = {0x39, 0x39, 0x3A, 0x3E, 0x3A, 0x39, 0x39, 0x39};

/* the things in the water: crates that float, fish that stay under */
#define CRATES          3
#define FISHES          2
static const unsigned char crate_x[CRATES] = {40, 98, 220};     /* on the stage: it repeats every 256 px */
static const unsigned char bob[8] = {0, 0, 1, 1, 2, 2, 1, 1};

unsigned char answer;               /* GSL_stripsInit's (for headless checks) */
unsigned char table;                /* the wave: which of the tables */
unsigned char level;                /* the foam's first line */
unsigned char moveAnswer;           /* the last GSL_stripsMove's */
unsigned char frame, tide, by_hand;

/* the strips from a table, the water where it was. The display is off till the
   first VBlank that shows them */
static void startStrips (void)
{
  SMS_displayOff();
  GSL_stripsPause();
  answer = GSL_stripsInit(tables[table], GSL_getCurrentX());
  if (answer != GSL_STRIPS_OK)
    for (;;) ;
  if (level != LEVEL)
    GSL_stripsMove(FOAM, 2, level);
}

static void crate (unsigned char x, unsigned char y)
{
  SMS_addSprite(x, y, CRATE_TILE);
  SMS_addSprite(x + 8, y, CRATE_TILE + 1);
  SMS_addSprite(x, y + 8, CRATE_TILE + 2);
  SMS_addSprite(x + 8, y + 8, CRATE_TILE + 3);
}

static void drawSprites (unsigned char x)
{
  unsigned char i, y, on;

  SMS_initSprites();
  for (i = 0; i != CRATES; ++i) {
    /* most of it out of the water, or on the floor */
    y = level - 9 + bob[((frame >> 3) + i * 3) & 7];
    if (y > CRATE_LOWEST)
      y = CRATE_LOWEST;
    on = crate_x[i] - x;
    crate(on, y);
  }
  for (i = 0; i != FISHES; ++i) {
    y = level + 22 + i * 24;
    if (y > FISH_LOWEST)
      continue;
    on = frame + i * 150 - x;
    SMS_addSprite(on, y, FISH_TILE);
    SMS_addSprite(on + 8, y, FISH_TILE + 1);
  }
}

void main (void)
{
  unsigned int keys, pressed, x, room, i;
  unsigned char wanted, dark;
  signed char dx;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);
  SMS_loadTiles(stage_tiles, 0, sizeof(stage_tiles));
  SMS_loadTiles(sprite_tiles, 256, sizeof(sprite_tiles));
  SMS_loadBGPalette(bg_palette);
  SMS_loadSpritePalette(sprite_palette);
  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);

  GSL_initializeMap(stage_map, stage_metatiles);
  GSL_positionWindow(0, 0);
  GSL_refreshVDP();
  level = LEVEL;
  startStrips();
  dark = 1;

  for (;;) {
    keys = SMS_getKeysStatus();
    pressed = SMS_getKeysPressed();

    /* the window along the stage */
    dx = 0;
    x = GSL_getCurrentX();
    if (keys & PORT_A_KEY_LEFT) {
      if (x >= SPEED) dx = -SPEED;
    } else if (keys & PORT_A_KEY_RIGHT) {
      room = GSL_getMapWidthInPixels() - SCREEN_WIDTH - MARGIN;
      if (x + SPEED <= room) dx = SPEED;
    }
    GSL_scroll(dx, 0);

    if (pressed & PORT_A_KEY_2) {
      if (++table == TABLES) table = 0;
      startStrips();
      dark = 1;
    }

    /* the water: on the pad from the first time, till then it comes and goes */
    wanted = level;
    if (keys & (PORT_A_KEY_UP | PORT_A_KEY_DOWN)) {
      by_hand = 1;
      if (keys & PORT_A_KEY_UP) --wanted;
      else ++wanted;
    } else if (!by_hand && !(frame & 1)) {
      if (tide) --wanted;
      else ++wanted;
    }
    if (wanted == LEVEL_TOP) tide = 0;
    if (wanted == LEVEL_BOTTOM) tide = 1;
    if (wanted != level && wanted >= LEVEL_TOP && wanted <= LEVEL_BOTTOM) {
      moveAnswer = GSL_stripsMove(FOAM, 2, wanted);
      if (moveAnswer == GSL_STRIPS_OK)
        level = wanted;
    }

    x = GSL_getCurrentX();
    GSL_stripsUpdate(x);
    drawSprites(x);
    if (keys & PORT_A_KEY_1)
      for (i = 0; i != 3500; ++i) {     /* a frame that takes too long */
        __asm nop __endasm;
      }

    SMS_waitForVBlank();
    GSL_VBlank();
    if (!(frame & 7)) {
      GSL_stripsSetColor(FOAM, 1, glint_foam[(frame >> 3) & 3]);
      GSL_stripsSetColor(WATER, 3, glint_water[(frame >> 3) & 7]);
    }
    GSL_stripsVBlank();
    SMS_copySpritestoSAT();
    if (dark) {
      SMS_displayOn();
      dark = 0;
    }
    ++frame;
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999, 0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1, 0, "GSXLib", "gsxlib_flood", "Strips with colours of their own: a stage that floods");
