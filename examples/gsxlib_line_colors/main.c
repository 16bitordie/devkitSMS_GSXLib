/* GSXLib line colours: changing palette colours in the middle of the screen.
 *
 * A measuring ROM for bands and zones with colours of their own: where on a
 * line a colour written from the line interrupt starts to show, how many
 * fit where nobody sees them written, and what else can hide them.
 *
 *   RULER COLOUR   one colour changed and put back on every line, each line
 *                  2 cycles later than the one above: a slanted bar. Its
 *                  edges are where each write shows - a smooth slope if at
 *                  once, a staircase if the VDP takes it in turns - and where
 *                  it leaves the picture is where writes stop showing.
 *   RULER DISPLAY  the same with the display turned off and on.
 *   OUTI           a cut: N colours written in one go, 16 cycles each.
 *   LINES          ...a few a line, over as many lines as it takes.
 *   BLANK          ...with the display off for a line (two past 9 colours):
 *                  it shows the backdrop colour alone.
 *   APART          N colours that aren't side by side in the palette: each
 *                  needs its address set, and two fit a line.
 *   BLANK APART    ...with the display off for a line (two past 4 colours).
 *   MAP COLOURS    32 cuts on one screen, each a cycle later than the one
 *                  above, to the cycle: a photo of it is the whole answer.
 *   MAP DISPLAY    the same with the display: when it can be turned back on.
 *
 * The cut test: every column of the card shows the N colours a pixel each,
 * all blue above the cut and all yellow below it (the sprites', red and
 * white). So a clean cut is a straight edge between two flat colours, and
 * whatever is written late or early shows as specks of the other colour on
 * the cut's line - or lower down, if a write was lost.
 *
 * The run is Z80 code this program writes in RAM (buildRun), padded to the
 * cycle, so that every method can be tried at every phase. Phases are counted
 * as in gsxlib_line_timing: from the start of the acceptance of the interrupt
 * on the line before the cut to the end of the OUT, here the first colour's.
 *
 * The maps don't go by the interrupt, which HALT leaves 0-3 cycles late: they
 * find the V counter's edge first (lockLine) and count from it.
 *
 * Controls: button 1 the next test, button 2 the one before, Up/Down pick a
 * setting, Left/Right change it.
 */

#include "SMSlib.h"

#define CARD_TOP      64        /* the cut test's card: lines 64-191 */
#define CUT_MIN       72
#define CUT_MAX       184
#define RULER_LINE    96        /* the rulers' first line, and how many */
#define RULER_LINES   80
#define RULER_STEP    2         /* the cycles each is later than the one above */
#define RULER_BAR     84        /* from its write to the one that undoes it */
#define PATTERN       96        /* 32 tiles after the font's 96: a line of the card */
#define TICKS         128       /* the ruler's marks: every 8 pixels, and every 32 */
#define LINE          228       /* cycles */
#define MAX_COLORS    14        /* entries 2-15 (18-31): 1 is the text's, 16 the backdrop */
#define MAX_APART     7         /* every other one of them */
#define BLANK_ONE     9         /* the colours that fit in one blanked line */
#define APART_ONE     4         /* ...with an address each */
#define MAP_TOP       64        /* the maps' first line */
#define MAP_ROWS      32        /* and their cuts: every 4 lines, a cycle later each */
#define MAP_PITCH     4
#define MAP_COLORS_MAX 6
#define MAP_WAKE      12        /* they start from the interrupt on the line before this one */
#define MAP_EDGE      32        /* the V counter first read this many cycles after its edge, or so */
#define MAP_HEAD      140       /* where a cut's code starts, on the line before it */
#define MAP_OFF       196       /* MAP DISPLAY: the display off, the first cut's */
#define MAP_ZERO      0         /* the edge's phase */

enum { RULER_COLOR, RULER_DISPLAY, OUTI, LINES, BLANK, APART, BLANK_APART, MAP_COLORS, MAP_DISPLAY, METHODS };
enum { ROW_METHOD, ROW_COLORS, ROW_PERLINE, ROW_PHASE, ROW_SYNC, ROW_TARGET, ROW_MOVE, ROWS };

typedef struct {
  unsigned char method, colors, perLine;
  unsigned int phase;
  unsigned char sync, sprites, move;
  const char *expect;
} Test;

#include "tests.h"

/* shared with isr_colors.s: the run's code, this frame's chain (copied by the
   VBlank hook) and the next frame's, which the main loop sets */
unsigned char lc_code[1200];
unsigned char lc_c3, lc_c4;
unsigned int lc_run;
unsigned char lc_nextArmed, lc_nextC3, lc_nextC4;
unsigned int lc_nextRun;
unsigned char lc_scratch;
unsigned char lc_paint;                     /* the next VBlank loads lc_setA */
unsigned char lc_setA[32];                  /* the CRAM above the cut */

extern void lc_hSync (void);
extern void lc_hDirect (void);
extern void lc_endSync (void);
extern void lc_endDirect (void);
extern void lc_vblank (void);
extern void lc_busyFrame (void);
extern void lc_frameStart (void);
extern volatile unsigned char VDPBlank;     /* SMSlib's */

/* the settings (global, for headless checks) */
unsigned char testNo;
Test now;
unsigned char cutLine = 128;
unsigned char poked;                        /* settings changed from outside */
unsigned char tooEarly;                     /* the phase asked for is before the code can be ready */
unsigned int lastWrite;                     /* the last colour's phase (the first's is now.phase) */
unsigned char lc_steps;                     /* the lines a map's run took to find the V counter's edge */
unsigned char stepsLow, stepsHigh;          /* ...least and most: how the interrupt comes to it */

static unsigned char setB[MAX_COLORS];
static unsigned char cursor, held, down = 1;
static unsigned int status[32];

static const char *const methodName[METHODS] = {
  "RULER COLOUR ", "RULER DISPLAY", "OUTI         ", "LINES        ", "BLANK        ", "APART        ",
  "BLANK APART  ", "MAP COLOURS  ", "MAP DISPLAY  "};
static const unsigned char mapColors[MAP_COLORS_MAX] = {
  RGB(3,3,0), RGB(3,3,3), RGB(3,0,0), RGB(0,3,0), RGB(0,3,3), RGB(3,0,3)};

static void lineHandler (void)              /* SMSlib's, should one ever reach it */
{
}

/* ---- the run's code ------------------------------------------------------ */

static unsigned char *pc;
static unsigned int cyc;                    /* cycles since the interrupt on the line before the cut */

static void op1 (unsigned char a, unsigned char t) { *pc++ = a; cyc += t; }
static void op2 (unsigned char a, unsigned char b, unsigned char t) { *pc++ = a; *pc++ = b; cyc += t; }
static void op3 (unsigned char a, unsigned int nn, unsigned char t)
{
  *pc++ = a;
  *pc++ = (unsigned char)nn;
  *pc++ = (unsigned char)(nn >> 8);
  cyc += t;
}

#define LD_A(n)       op2(0x3E, (n), 7)
#define LD_B(n)       op2(0x06, (n), 7)
#define LD_C(n)       op2(0x0E, (n), 7)
#define LD_DE(nn)     op3(0x11, (nn), 10)
#define LD_HL(nn)     op3(0x21, (nn), 10)
#define OUT_CTRL_A()  op2(0xD3, 0xBF, 11)
#define OUT_DATA_A()  op2(0xD3, 0xBE, 11)
#define OUT_C_D()     op2(0xED, 0x51, 12)
#define OUT_C_E()     op2(0xED, 0x59, 12)
#define OUT_C_H()     op2(0xED, 0x61, 12)
#define OUT_C_L()     op2(0xED, 0x69, 12)
#define OUT_C_A()     op2(0xED, 0x79, 12)
#define OUTI_()       op2(0xED, 0xA3, 16)
#define JP(nn)        op3(0xC3, (nn), 10)

/* nothing until cycle t, to the cycle; A is lost */
static void padTo (unsigned int t)
{
  unsigned char odd;
  if (t < cyc) {
    tooEarly = 1;
    return;
  }
  odd = (unsigned char)(t - cyc) & 3;
  if (odd == 1 && t - cyc >= 9)
    op2(0xED, 0x5F, 9);                     /* ld a, r */
  else if (odd == 2 && t - cyc >= 10)
    JP((unsigned int)pc + 3);
  else if (odd == 3 && t - cyc >= 7)
    LD_A(0);
  else if (odd)
    tooEarly = 1;
  while (t >= cyc + 4)
    op1(0x00, 4);
}

static void setAddress (unsigned char entry)
{
  LD_A(entry);
  OUT_CTRL_A();
  LD_A(0xC0);
  OUT_CTRL_A();
}

/* SYNC: sleep till the interrupt on the line before the cut; else it is the
   one that brought us here */
static void ready (void)
{
  if (now.sync) {
    op1(0xFB, 4);                           /* ei */
    op1(0x76, 4);                           /* halt: back 59 cycles in */
    cyc = 59;
    op1(0xF3, 4);                           /* di */
  }
}

/* the V counter's edge, to the cycle: read every 227 cycles, one less than a
   line, it goes up by one each time - till the read slips behind the edge, and
   finds the same line again. Then down to the line before MAP_TOP, whose cycles
   are counted from its own edge */
static void lockLine (void)
{
  unsigned char *loop, *out;
  padTo(LINE + MAP_EDGE - 28);
  LD_DE(0);
  LD_B(0xFF);
  loop = pc;
  op2(0xDB, 0x7E, 11);                      /* in a, (0x7E) */
  op1(0xB8, 4);                             /* cp b */
  op1(0x47, 4);                             /* ld b, a */
  op2(0x28, 0, 7);                          /* jr z, found */
  out = pc;
  op1(0x14, 4);                             /* inc d */
  cyc = 30;
  padTo(LINE - 1 - 10);
  JP((unsigned int)loop);
  out[-1] = (unsigned char)(pc - out);
  cyc = MAP_ZERO + 20;                      /* found: 31 from the read, which shows the counter 11 cycles in */
  op1(0x7A, 4);                             /* ld a, d */
  op3(0x32, (unsigned int)&lc_steps, 13);
  LD_A(MAP_TOP - 3);
  op1(0x90, 4);                             /* sub b: the lines to go, less one */
  op3(0xDA, (unsigned int)lc_endSync, 10);  /* jp c: too late for this frame */
  op1(0x3C, 4);                             /* inc a */
  op1(0x47, 4);                             /* ld b, a */
  loop = pc;
  {
    unsigned int from = cyc;
    padTo(from + LINE - 13);
    op2(0x10, (unsigned char)(loop - pc - 2), 13);   /* djnz */
    cyc = from - 5;
  }
}

static void buildRun (void)
{
  unsigned char entry = now.sprites ? 18 : 2;
  unsigned char reg1 = 0x62;                /* the display on, tall sprites, the VBlank's interrupt */
  unsigned int first = now.phase;
  unsigned char i, k, m, *loop;

  pc = lc_code;
  cyc = 47;                                 /* what lc_hDirect starts it at */
  tooEarly = 0;

  switch (now.method) {
    case RULER_COLOR:
      /* D the new colour, E the old one, H L the entry's address */
      setAddress(2);
      LD_C(0xBF);
      LD_DE((RGB(3,3,0) << 8) | RGB(0,0,2));
      LD_HL(0x02C0);
      LD_B(RULER_LINES);
      ready();
      padTo(first - 15);
      loop = pc;
      op1(0x7A, 4);                         /* ld a, d */
      OUT_DATA_A();                         /* the phase */
      padTo(first + RULER_BAR - 15 - 24);   /* the VDP may take a while to do it: the address stays till then */
      OUT_C_H();
      OUT_C_L();
      op1(0x7B, 4);                         /* ld a, e */
      OUT_DATA_A();
      padTo(first - 15 + LINE + RULER_STEP - 13 - 24);
      OUT_C_H();
      OUT_C_L();
      op2(0x10, (unsigned char)(loop - pc - 2), 13);   /* djnz */
      lastWrite = first + RULER_BAR;
      break;

    case RULER_DISPLAY:
      LD_C(0xBF);
      LD_DE(((unsigned int)(reg1 & ~0x40) << 8) | 0x81);
      LD_HL((unsigned int)reg1 << 8);
      LD_B(RULER_LINES);
      ready();
      padTo(first - 24);
      loop = pc;
      OUT_C_D();
      OUT_C_E();                            /* off: the phase */
      padTo(first + RULER_BAR - 24);
      OUT_C_H();
      OUT_C_E();                            /* on */
      padTo(first - 24 + LINE + RULER_STEP - 13);
      op2(0x10, (unsigned char)(loop - pc - 2), 13);
      lastWrite = first + RULER_BAR;
      break;

    case OUTI:
      setAddress(entry);
      LD_C(0xBE);
      LD_HL((unsigned int)setB);
      ready();
      padTo(first - 16);
      for (i = 0; i != now.colors; ++i)
        OUTI_();
      lastWrite = cyc;
      break;

    case LINES:
      setAddress(entry);
      LD_C(0xBE);
      LD_HL((unsigned int)setB);
      ready();
      for (i = 0; i != now.colors; ) {
        padTo(first - 16);
        for (k = 0; k != now.perLine && i != now.colors; ++k, ++i)
          OUTI_();
        lastWrite = cyc;
        first += LINE;
      }
      break;

    case BLANK:
      /* a register write moves the VDP's address: the colours' goes after it */
      LD_C(0xBF);
      LD_DE(((unsigned int)(reg1 & ~0x40) << 8) | 0x81);
      LD_HL((unsigned int)setB);
      ready();
      padTo(first - 24);
      OUT_C_D();
      OUT_C_E();                            /* off: the phase */
      setAddress(entry);
      op1(0x0D, 4);                         /* dec c: the data port */
      for (i = 0; i != now.colors; ++i)
        OUTI_();
      op1(0x0C, 4);
      m = now.colors > BLANK_ONE ? 2 : 1;
      for (k = 0; k != m; ++k)
        first += LINE;
      padTo(first - 31);
      LD_A(reg1);
      OUT_C_A();
      OUT_C_E();                            /* on, a line or two later */
      lastWrite = cyc;
      break;

    case APART:
      /* every other entry, so each needs its own address: two a line, the
         first's sent before, the second's between the two */
      LD_C(0xBF);
      ready();
      for (i = 0; i < now.colors; i += 2) {
        LD_DE(0xC000 | setB[i + 1]);        /* D the address's second byte, E the second colour */
        LD_HL(entry + 2 * i + 2);           /* L its first byte */
        setAddress(entry + 2 * i);
        padTo(first - 18);
        LD_A(setB[i]);
        OUT_DATA_A();                       /* the phase */
        if (i + 1 != now.colors) {
          OUT_C_L();
          OUT_C_D();
          op1(0x7B, 4);                     /* ld a, e */
          OUT_DATA_A();                     /* 39 later */
        }
        lastWrite = cyc;
        first += LINE;
        padTo(cyc + 40);                    /* done before the address moves */
      }
      break;

    case BLANK_APART:
      LD_C(0xBF);
      LD_DE(((unsigned int)(reg1 & ~0x40) << 8) | 0x81);
      LD_B(0xC0);
      ready();
      padTo(first - 24);
      OUT_C_D();
      OUT_C_E();                            /* off: the phase */
      for (i = 0; i != now.colors; ++i) {
        LD_A(entry + 2 * i);
        OUT_CTRL_A();
        op2(0xED, 0x41, 12);                /* out (c), b */
        LD_A(setB[i]);
        OUT_DATA_A();                       /* 48 cycles each */
      }
      first += (now.colors > APART_ONE ? 2 * LINE : LINE) + 4;    /* 4 late, for four to fit */
      padTo(first - 31);
      LD_A(reg1);
      OUT_C_A();
      OUT_C_E();
      lastWrite = cyc;
      break;

    case MAP_COLORS:
      ready();
      lockLine();
      setAddress(2);
      LD_C(0xBE);
      LD_HL((unsigned int)setB);
      LD_DE(MAP_ROWS << 8);
      padTo(MAP_HEAD);
      loop = pc;
      padTo(first - 16);
      OUTI_();                              /* the phase */
      for (i = 1; i != now.colors; ++i) {
        padTo(first + (unsigned int)i * now.perLine - 16);
        OUTI_();
      }
      lastWrite = cyc;
      padTo(3 * LINE);                      /* two lines below the cut, the card's colour back */
      setAddress(2);
      LD_A(RGB(0,0,2));
      for (i = 0; i != now.colors; ++i) {
        OUT_DATA_A();
        padTo(cyc + 28);                    /* each done before the next; A stays */
      }
      setAddress(2);
      LD_HL((unsigned int)setB);
      padTo(MAP_HEAD + MAP_PITCH * LINE + 1 - 14);
      op1(0x15, 4);                         /* dec d */
      op3(0xC2, (unsigned int)loop, 10);    /* jp nz */
      break;

    case MAP_DISPLAY:
      ready();
      lockLine();
      LD_C(0xBF);
      LD_DE(((unsigned int)(reg1 & ~0x40) << 8) | 0x81);
      LD_HL((unsigned int)reg1 << 8);
      LD_B(MAP_ROWS);
      padTo(MAP_HEAD);
      loop = pc;
      padTo(MAP_OFF - 24);
      OUT_C_D();
      OUT_C_E();                            /* off, out of sight */
      padTo(first + LINE - 24);
      OUT_C_H();
      OUT_C_E();                            /* on, a line later: the phase */
      lastWrite = cyc;
      padTo(MAP_HEAD + MAP_PITCH * LINE + 1 - 14);
      op1(0x05, 4);                         /* dec b */
      op3(0xC2, (unsigned int)loop, 10);    /* jp nz: too far for djnz */
      break;
  }
  JP((unsigned int)(now.sync ? lc_endSync : lc_endDirect));
}

/* ---- the text --------------------------------------------------------------- */

static unsigned char put (unsigned char x, const char *s)
{
  while (*s)
    status[x++] = (unsigned char)(*s++ - 32);
  return x;
}

static unsigned char putNum (unsigned char x, unsigned int v, unsigned char digits)
{
  unsigned char i = digits;
  do {
    status[x + --i] = (unsigned char)(v % 10 + '0' - 32);
    v /= 10;
  } while (i && v);
  while (i)
    status[x + --i] = 0;
  return x + digits;
}

static void clearRow (void)
{
  unsigned char x;
  for (x = 0; x != 32; ++x)
    status[x] = 0;
}

/* ---- the picture ----------------------------------------------------------- */

/* the card's line: pixel x in colour 2 + x mod N (every other one, apart), so
   that every colour shows all along it (the rulers': colour 2 alone) */
static void loadPattern (unsigned char n, unsigned char step)
{
  unsigned char tile[32], t, u, y, c = 0, p0, p1, p2, p3;
  for (t = 0; t != 32; ++t) {
    p0 = p1 = p2 = p3 = 0;
    for (u = 0; u != 8; ++u) {
      y = c * step + 2;
      p0 = (unsigned char)(p0 << 1) | (y & 1);
      p1 = (unsigned char)(p1 << 1) | ((y >> 1) & 1);
      p2 = (unsigned char)(p2 << 1) | ((y >> 2) & 1);
      p3 = (unsigned char)(p3 << 1) | ((y >> 3) & 1);
      if (++c == n)
        c = 0;
    }
    for (y = 0; y != 32; y += 4) {
      tile[y] = p0;
      tile[y + 1] = p1;
      tile[y + 2] = p2;
      tile[y + 3] = p3;
    }
    SMS_loadTiles(tile, PATTERN + t, 32);
  }
}

/* the maps': a tile of each colour alone */
static void loadSolid (void)
{
  unsigned char tile[32], i, y;
  for (i = 0; i != MAX_COLORS; ++i) {
    for (y = 0; y != 32; ++y)
      tile[y] = ((i + 2) >> (y & 3)) & 1 ? 0xFF : 0;
    SMS_loadTiles(tile, PATTERN + i, 32);
  }
}

static void loadTicks (void)                /* white marks on black: short, and long on every fourth */
{
  unsigned char tile[32], k, y;
  for (k = 0; k != 2; ++k) {
    for (y = 0; y != 32; ++y)
      tile[y] = (y & 3) == 0 && (k || y >= 20) ? 0x80 : 0;
    SMS_loadTiles(tile, TICKS + k, 32);
  }
}

static void drawCard (void)
{
  unsigned char row, x, ruler = now.method <= RULER_DISPLAY;
  for (row = CARD_TOP / 8; row != 24; ++row) {
    SMS_setNextTileatXY(0, row);
    for (x = 0; x != 32; ++x)
      SMS_setTile(PATTERN + x);
  }
  if (ruler) {
    for (row = RULER_LINE / 8 - 1; ; row = (RULER_LINE + RULER_LINES) / 8) {
      SMS_setNextTileatXY(0, row);
      for (x = 0; x != 32; ++x)
        SMS_setTile(TICKS + ((x & 3) == 0));
      if (row > RULER_LINE / 8)
        break;
    }
    SMS_setNextTileatXY(0, RULER_LINE / 8 - 2);
    for (x = 0; x != 32; ++x)
      SMS_setTile(0);
    SMS_printatXY(0, RULER_LINE / 8 - 2, "    32  64  96  128 160 192 224");
  }
}

/* the maps' card: every other cut's phase at the left, and a column for each
   colour, side by side (the display's: blue alone, for its sprites) */
static void drawMap (void)
{
  unsigned char row, x, n = now.method == MAP_COLORS ? now.colors : 1;
  unsigned int v = now.phase;
  for (row = MAP_TOP / 8; row != 24; ++row) {
    clearRow();
    putNum(1, v, 3);
    v += 8 / MAP_PITCH;
    for (x = 0; x != 28; ++x)
      status[x + 4] = PATTERN + x * n / 28;
    SMS_loadTileMap(0, row, status, 64);
  }
}

/* sprites down the whole card, in its pattern's columns: eight across it, edge
   to edge, when it is their colours that change; three in the middle to see
   what the display off does to them; none by the colour ruler */
static void placeSprites (void)
{
  static const unsigned char all[8] = {8, 40, 80, 112, 144, 184, 216, 248};
  static const unsigned char few[3] = {56, 120, 192};
  const unsigned char *at = now.sprites ? all : few;
  unsigned char n = now.sprites ? 8 : 3, y, i;
  SMS_initSprites();
  if (now.method == MAP_DISPLAY) {          /* eight a line, in their order */
    for (y = MAP_TOP; y < 192; y += 16)
      for (i = 0; i != 8; ++i)
        SMS_addSprite(40 + 28 * i, y, PATTERN);
  } else if (now.method != RULER_COLOR && now.method != MAP_COLORS)
    for (y = CARD_TOP; y < 192; y += 16)
      for (i = 0; i != n; ++i)
        SMS_addSprite(at[i], y, PATTERN + (at[i] >> 3 & 0x1E));
  SMS_copySpritestoSAT();
}

static void setColors (void)
{
  unsigned char i;
  for (i = 0; i != 32; ++i)
    lc_setA[i] = i < 16 ? RGB(0,0,2) : RGB(2,0,0);
  lc_setA[0] = RGB(0,0,0);
  lc_setA[1] = RGB(3,3,3);                  /* the text */
  lc_setA[16] = RGB(0,3,0);                 /* the backdrop: what the display off shows */
  for (i = 0; i != MAX_COLORS; ++i)
    setB[i] = now.sprites ? RGB(3,3,3) : RGB(3,3,0);
  if (now.method == MAP_COLORS)             /* each its own, to tell who wrote what */
    for (i = 0; i != MAP_COLORS_MAX; ++i)
      setB[i] = mapColors[i];
}

/* ---- the settings' text ---------------------------------------------------- */

static void item (unsigned char x, unsigned char which, const char *name)
{
  if (cursor == which)
    status[x] = '>' - 32;
  put(x + 1, name);
}

static void drawStatus (void)
{
  clearRow();
  put(1, "LINE COLOURS");
  putNum(put(16, "TEST "), testNo + 1, 2);
  putNum(put(23, " OF "), TESTS, 2);
  SMS_loadTileMap(0, 0, status, 64);
  clearRow();
  put(1, tooEarly ? "PHASE TOO EARLY FOR THE CODE" : now.expect);
  SMS_loadTileMap(0, 1, status, 64);
  clearRow();
  SMS_loadTileMap(0, 2, status, 64);
  item(1, ROW_METHOD, "METHOD ");
  put(9, methodName[now.method]);
  SMS_loadTileMap(0, 3, status, 64);
  clearRow();
  item(1, ROW_COLORS, "COLOURS");
  putNum(10, now.colors, 2);
  item(16, ROW_PERLINE, now.method == MAP_COLORS ? "SPACING" : "PER LINE");
  putNum(26, now.perLine, 2);
  SMS_loadTileMap(0, 4, status, 64);
  clearRow();
  item(1, ROW_PHASE, "PHASE");
  putNum(9, now.phase, 3);
  put(17, "LAST");
  putNum(25, lastWrite, 3);
  SMS_loadTileMap(0, 5, status, 64);
  clearRow();
  item(1, ROW_SYNC, "SYNC");
  if (now.method >= MAP_COLORS) {           /* the lines it took to find the edge */
    putNum(7, stepsLow == 255 ? 0 : stepsLow, 2);
    putNum(put(9, "-"), stepsHigh, 2);
  } else {
    put(9, now.sync ? " ON" : "OFF");
  }
  item(16, ROW_TARGET, "TARGET");
  put(24, now.sprites ? "SPRITES" : "BACKGR.");
  SMS_loadTileMap(0, 6, status, 64);
  clearRow();
  item(1, ROW_MOVE, "MOVE");
  put(9, now.move ? " ON" : "OFF");
  put(17, "1:NEXT 2:BACK");
  SMS_loadTileMap(0, 7, status, 64);
}

/* ---- the settings ------------------------------------------------------------ */

/* the next frame's cut: the run's interrupt is the one two lines before it
   (SYNC) or the one before (see isr_colors.s) */
static void aimCut (void)
{
  unsigned char line = now.method <= RULER_DISPLAY ? RULER_LINE + 1 : now.method >= MAP_COLORS ? MAP_WAKE : cutLine;
  lc_nextC3 = now.sync ? line - 10 : line - 9;
}

static void apply (void)
{
  if ((now.method == APART || now.method == BLANK_APART) && now.colors > MAX_APART)
    now.colors = MAX_APART;
  if (now.method <= RULER_DISPLAY || now.method >= MAP_COLORS)
    now.sync = 1;                           /* its lines are counted one after another */
  if (now.method >= MAP_COLORS)
    now.sprites = now.move = 0;
  if (now.method == MAP_COLORS) {
    if (now.colors > MAP_COLORS_MAX)
      now.colors = MAP_COLORS_MAX;
    if (now.perLine < 16)
      now.perLine = 16;                     /* OUTI's */
  } else if (now.perLine > 8) {
    now.perLine = 3;
  }
  stepsLow = 255;
  stepsHigh = 0;
  lc_nextArmed = 0;                         /* nothing touches the VDP while this does */
  SMS_waitForVBlank();                      /* the last frame's chain may be armed yet */
  SMS_waitForVBlank();
  setColors();
  buildRun();
  lc_paint = 1;
  SMS_waitForVBlank();                      /* and from here on nothing moves its address */
  SMS_VRAMmemsetW(0x3F00, 0xE0E0, 64);      /* the sprites away while the card changes */
  if (now.method >= MAP_COLORS) {
    loadSolid();
    drawMap();
  } else {
    loadPattern(now.method <= RULER_DISPLAY ? 1 : now.colors, now.method >= APART ? 2 : 1);
    drawCard();
  }
  drawStatus();
  placeSprites();
  if (!now.move)
    cutLine = 128;
  aimCut();
  lc_nextC4 = now.sync ? 0 : 255;
  lc_nextRun = (unsigned int)(now.sync ? lc_hSync : lc_hDirect);
  lc_nextArmed = !tooEarly;
  lc_steps = 0;
  SMS_waitForVBlank();
}

static void loadTest (void)
{
  now = tests[testNo];
}

static unsigned int stepValue (unsigned int v, signed char by, unsigned int lo, unsigned int hi)
{
  if (by < 0)
    return v > lo ? v - 1 : lo;
  return v < hi ? v + 1 : hi;
}

static void change (signed char by)
{
  switch (cursor) {
    case ROW_METHOD: now.method = (unsigned char)stepValue(now.method, by, 0, METHODS - 1); break;
    case ROW_COLORS: now.colors = (unsigned char)stepValue(now.colors, by, 1, now.method >= APART && now.method != MAP_COLORS ? MAX_APART : MAX_COLORS); break;
    case ROW_PERLINE:
      if (now.method == MAP_COLORS)         /* OUTI's 16 cycles, or 4 more at a time */
        now.perLine = by < 0 ? (now.perLine > 16 ? now.perLine - 4 : 16) : now.perLine < 40 ? now.perLine + 4 : 40;
      else
        now.perLine = (unsigned char)stepValue(now.perLine, by, 1, 8);
      break;
    case ROW_PHASE: now.phase = stepValue(now.phase, by, 78, 330); break;
    case ROW_SYNC: now.sync ^= 1; break;
    case ROW_TARGET: now.sprites ^= 1; break;
    case ROW_MOVE: now.move ^= 1; break;
  }
}

void main (void)
{
  unsigned int kp, kh;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);
  SMS_autoSetUpTextRenderer();              /* the font in tiles 0-95, colours 0 and 1 */
  SMS_displayOff();
  loadTicks();
  SMS_useFirstHalfTilesforSprites(1);
  SMS_setSpriteMode(SPRITEMODE_TALL);
  SMS_setBackdropColor(0);
  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
  SMS_setLineInterruptHandler(lineHandler);
  SMS_setLineCounter(255);
  /* the line interrupt stays off here: the VBlank hook turns it on for the
     frames that run a chain, and the run turns it off as it ends - both
     writing register 0 directly, so nothing past this point may change
     registers 0 or 1 through SMSlib */
  testNo = START_TEST;
  loadTest();
  setColors();
  SMS_setFrameInterruptHandler(lc_vblank);
  SMS_displayOn();
  apply();

  for (;;) {                                /* from here on, always just past a VBlank */
    lc_frameStart();

    if (now.method >= MAP_COLORS && lc_steps) {
      kp = stepsLow + stepsHigh;
      if (lc_steps < stepsLow)
        stepsLow = lc_steps;
      if (lc_steps > stepsHigh)
        stepsHigh = lc_steps;
      if (kp != stepsLow + stepsHigh)
        drawStatus();                       /* still in the VBlank */
    }

    if (now.move && now.method > RULER_DISPLAY) {
      if (down) {
        if (++cutLine == CUT_MAX)
          down = 0;
      } else if (--cutLine == CUT_MIN) {
        down = 1;
      }
      aimCut();
    }

    kp = SMS_getKeysPressed();
    kh = SMS_getKeysHeld() & (PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT);
    if (kp & PORT_A_KEY_1) {
      testNo = testNo == TESTS - 1 ? 0 : testNo + 1;
      loadTest();
      poked = 1;
    } else if (kp & PORT_A_KEY_2) {
      testNo = testNo ? testNo - 1 : TESTS - 1;
      loadTest();
      poked = 1;
    } else if (kp & PORT_A_KEY_UP) {
      cursor = cursor ? cursor - 1 : ROWS - 1;
      poked = 1;
    } else if (kp & PORT_A_KEY_DOWN) {
      cursor = cursor == ROWS - 1 ? 0 : cursor + 1;
      poked = 1;
    }
    if (!(kh | (kp & (PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT)))) {
      held = 0;
    } else {
      if (held == 0 || held == 6) {         /* each change takes a few frames as it is */
        change((kp | kh) & PORT_A_KEY_LEFT ? -1 : 1);
        poked = 1;
      }
      if (held != 6)
        ++held;
    }
    if (poked) {
      poked = 0;
      apply();
      continue;
    }

    VDPBlank = 0;
    lc_busyFrame();
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"GSXLib","GSXLib line colours","palette colours changed in the middle of the screen: where the writes show, how many fit, what hides them");
