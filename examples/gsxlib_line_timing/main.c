/* GSXLib line timing: where a scroll written from a line interrupt lands.
 *
 * A measuring ROM for per-line scroll (bands thinner than a tile row): three
 * ways to write register 8 once a scanline, each with its write movable four
 * cycles at a time, against two test bands.
 *
 *   HALT      the reference (examples/gsxlib_layers_1px): the interrupt the
 *             line before the run sleeps through the run's, in HALT, and
 *             writes after each one - every write on the same cycle of its
 *             line. The CPU is kept for the run.
 *   CYCLES    the run's interrupt writes every line itself, 228 cycles - a
 *             line - apart. The CPU is kept for the run, and nothing is asked
 *             of the main loop.
 *   LINE IRQ  an interrupt every line, each writing its own: the main loop
 *             keeps about half of every line.
 *
 * The bands are bars drawn shifted line by line; a line's scroll value shifts
 * them back straight, but only on the line it was written for. The top
 * band's values are written for the line after the interrupt's (+1), the
 * bottom band's for the one after that (+2). Whichever band shows straight
 * bars says where a write at that phase lands; jagged bars in both, or bars
 * that shimmer, say it lands on no line steadily.
 *
 * The phase is counted the way GSXStrips counts its 301: cycles from the
 * start of the interrupt's acceptance to the end of the OUT that writes
 * register 8. LOAD BUSY keeps the main loop on long instructions, which an
 * interrupt waits up to 22 cycles for (and measures what each method costs);
 * LOAD HALT keeps it asleep, so interrupts are taken 0-3 cycles after they
 * come.
 *
 * Controls: button 1 mode, button 2 load, Left/Right phase -4/+4,
 * Down/Up phase -32/+32.
 */

#include "SMSlib.h"

#define RUN_FIRST     38        /* slot 0: the interrupt on line 38 */
#define SLOTS         98        /* slots 0-97, lines 38-135 */
#define BAND1_TOP     40        /* rows 5-9: written for the next line */
#define BAND1_END     80
#define BAND2_TOP     96        /* rows 12-16: written for the line after */
#define BAND2_END     136

#define STRIPE_TILE   96        /* after the font's 96 */
#define AVERAGE       16        /* frames the cost is averaged over */
#define TURN_CYCLES   96        /* a turn of tt_busyFrame's loop */
#define NTSC_FRAME    59736UL   /* 228 cycles x 262 lines */
#define PAL_FRAME     71364UL   /* 228 x 313 */
#define PAL_TURNS     620       /* a baseline over it is a PAL frame's: NTSC's
                                   is ~560 turns, PAL's ~680 (both V counters
                                   end at 0xFF, so it can't tell them apart) */

enum { MODE_HALT, MODE_CYCLES, MODE_LINEIRQ, MODE_OFF, MODES };

/* shared with isr_timing.s: the run's values, this frame's chain (copied by
   the VBlank hook) and the next frame's, which the main loop sets */
unsigned char tt_table[SLOTS];
unsigned char tt_slots = SLOTS;
unsigned char tt_c3, tt_c4;
unsigned int tt_runEntry, tt_entryA;
unsigned char tt_nextArmed, tt_nextC3, tt_nextC4;
unsigned int tt_nextRun, tt_nextEntryA;
unsigned char tt_scratch;

extern void tt_hRunA (void);
extern void tt_hRunB (void);
extern void tt_hRunC (void);
extern void tt_slideA (void);
extern void tt_vblank (void);
extern unsigned int tt_busyFrame (void);
extern void tt_haltFrame (void);
extern void tt_frameStart (void);           /* a frame's mark, for headless checks */
extern volatile unsigned char VDPBlank;     /* SMSlib's, set by its ISR on the VBlank */

/* the settings and the meter (global, for headless checks) */
unsigned char mode = MODE_OFF;              /* OFF while the baseline is measured */
unsigned char load;                         /* 0 busy, 1 asleep */
unsigned char delay[3] = {0, 60, 0};        /* NOPs into each mode's slide */
unsigned int iters;                         /* the last frame's load turns */
unsigned int baseline;                      /* ...with nothing armed */
unsigned int frameTenths, lineTenths;       /* the cost, in tenths of a percent */
unsigned char poked;                        /* settings changed from outside (headless checks) */

static const unsigned char baseCycles[3] = {111, 63, 63};
static const unsigned char maxDelay[3] = {20, 112, 24};
static const unsigned char runLines[3] = {100, 98, 99};     /* the lines a run keeps */
static const unsigned char shift[8] = {0, 4, 1, 6, 2, 7, 3, 5};
static const char *const modeName[MODES] = {"HALT    ", "CYCLES  ", "LINE IRQ", "OFF     "};

static unsigned int status[4][32];          /* rows 0-3 */
static unsigned char pal, held, flushRow;

static void lineHandler (void)              /* SMSlib's, should one ever reach it */
{
}

/* ---- the test pattern ------------------------------------------------- */

/* bar pixels where (u + shift[y]) mod 8 < 4: colour 1 the bars, 2 the gaps.
   Line y shows them straight with scroll shift[y], as the screen shows the
   background at x - scroll */
static void loadStripeTile (void)
{
  unsigned char tile[32], y, u, bars;
  for (y = 0; y != 8; ++y) {
    bars = 0;
    for (u = 0; u != 8; ++u)
      if (((u + shift[y]) & 7) < 4)
        bars |= 0x80 >> u;
    tile[y * 4] = bars;
    tile[y * 4 + 1] = (unsigned char)~bars;
    tile[y * 4 + 2] = 0;
    tile[y * 4 + 3] = 0;
  }
  SMS_loadTiles(tile, STRIPE_TILE, 32);
}

/* slot k (the interrupt on line 38 + k): the value for line 39 + k if that
   is in the top band, for 40 + k if that is in the bottom one, else 0 */
static void buildTable (void)
{
  unsigned char k, line;
  for (k = 0; k != SLOTS; ++k) {
    line = RUN_FIRST + k;
    if (line + 1 >= BAND1_TOP && line + 1 < BAND1_END)
      tt_table[k] = shift[(line + 1) & 7];
    else if (line + 2 >= BAND2_TOP && line + 2 < BAND2_END)
      tt_table[k] = shift[(line + 2) & 7];
    else
      tt_table[k] = 0;
  }
}

static void fillRow (unsigned char row, unsigned int tile)
{
  unsigned char x;
  SMS_setNextTileatXY(0, row);
  for (x = 0; x != 32; ++x)
    SMS_setTile(tile);
}

/* ---- the status rows ---------------------------------------------------- */

static unsigned char put (unsigned int *row, unsigned char x, const char *s)
{
  while (*s)
    row[x++] = (unsigned char)(*s++ - 32);
  return x;
}

/* v, right-aligned in `digits` places, spaces in front */
static unsigned char putNum (unsigned int *row, unsigned char x, unsigned int v, unsigned char digits)
{
  unsigned char i = digits;
  do {
    row[x + --i] = (unsigned char)(v % 10 + '0' - 32);
    v /= 10;
  } while (i && v);
  while (i)
    row[x + --i] = 0;
  return x + digits;
}

static unsigned char putTenths (unsigned int *row, unsigned char x, unsigned int tenths)
{
  x = putNum(row, x, tenths / 10, 3);
  row[x++] = '.' - 32;
  row[x++] = (unsigned char)(tenths % 10 + '0' - 32);
  row[x++] = '%' - 32;
  return x;
}

static void clearRow (unsigned int *row)
{
  unsigned char x;
  for (x = 0; x != 32; ++x)
    row[x] = 0;
}

static void drawCost (void)
{
  unsigned int *row = status[3];
  unsigned char x;
  clearRow(row);
  if (!baseline) {
    put(row, 1, "MEASURING THE BASELINE...");
  } else if (load) {
    put(row, 1, "COST: ONLY WITH LOAD BUSY");
  } else {
    x = put(row, 1, "FRAME");
    x = putTenths(row, x, frameTenths);
    x = put(row, x + 1, " 32 LINES");
    putTenths(row, x, lineTenths);
  }
}

static void drawSettings (void)
{
  unsigned int *row;
  unsigned char x;

  row = status[0];
  clearRow(row);
  put(row, 1, "LINE TIMING TEST");
  if (baseline)
    put(row, 27, pal ? "PAL" : "NTSC");

  row = status[1];
  clearRow(row);
  x = put(row, 1, "MODE ");
  put(row, x, modeName[mode]);
  put(row, 19, load ? "LOAD HALT" : "LOAD BUSY");

  row = status[2];
  clearRow(row);
  x = put(row, 1, "PHASE ");
  if (mode == MODE_OFF) {
    put(row, x, "---");
  } else {
    x = putNum(row, x, baseCycles[mode] + 4 * delay[mode], 3);
    put(row, x, " CYCLES IN");
  }

  drawCost();
}

/* ---- the settings ------------------------------------------------------- */

/* the next frame's chain (see isr_timing.s), handed over in one go: the
   VBlank hook copies it for its frame */
static void updateSettings (void)
{
  unsigned char d = 0, armed = 1, c3 = RUN_FIRST - 8, c4 = 0;
  unsigned int run = 0, entryA = 0;
  if (mode == MODE_OFF)
    armed = 0;
  else
    d = delay[mode];
  if (mode == MODE_HALT) {
    c3 = RUN_FIRST - 1 - 8;                 /* the run's interrupt the line before slot 0 */
    run = (unsigned int)tt_hRunA;
    entryA = (unsigned int)tt_slideA + 24 - d;
  } else if (mode == MODE_CYCLES) {
    c4 = 255;                               /* no interrupt after the run's */
    run = (unsigned int)tt_hRunB - d;
  } else if (mode == MODE_LINEIRQ) {
    run = (unsigned int)tt_hRunC - d;
  }
  __asm di __endasm;
  tt_nextArmed = armed;
  tt_nextC3 = c3;
  tt_nextC4 = c4;
  tt_nextRun = run;
  tt_nextEntryA = entryA;
  __asm ei __endasm;
}

static void step (unsigned int dir)
{
  int d;
  if (mode == MODE_OFF)
    return;
  d = delay[mode];
  if (dir & PORT_A_KEY_LEFT)
    d -= 1;
  else if (dir & PORT_A_KEY_RIGHT)
    d += 1;
  else if (dir & PORT_A_KEY_DOWN)
    d -= 8;
  else
    d += 8;
  if (d < 0)
    d = 0;
  if (d > maxDelay[mode])
    d = maxDelay[mode];
  delay[mode] = (unsigned char)d;
}

void main (void)
{
  unsigned int kp, dir;
  unsigned long sum = 0, cycles;
  unsigned char frames = 0, settle = 2, changed;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);
  SMS_autoSetUpTextRenderer();              /* font in tiles 0-95, colours 0 and 1 */
  SMS_displayOff();
  SMS_setBGPaletteColor(2, RGB(0, 0, 2));
  loadStripeTile();

  fillRow(5, STRIPE_TILE);
  fillRow(6, STRIPE_TILE);
  fillRow(7, STRIPE_TILE);
  fillRow(8, STRIPE_TILE);
  fillRow(9, STRIPE_TILE);
  fillRow(10, STRIPE_TILE);
  fillRow(12, STRIPE_TILE);
  fillRow(13, STRIPE_TILE);
  fillRow(14, STRIPE_TILE);
  fillRow(15, STRIPE_TILE);
  fillRow(16, STRIPE_TILE);
  fillRow(17, STRIPE_TILE);
  SMS_printatXY(1, 4, "WRITTEN FOR THE NEXT LINE:");
  SMS_printatXY(1, 11, "WRITTEN FOR THE LINE AFTER:");
  SMS_printatXY(1, 19, "BUTTON 1 MODE    2 LOAD");
  SMS_printatXY(1, 20, "LEFT/RIGHT  PHASE -4 / +4");
  SMS_printatXY(1, 21, "DOWN/UP     PHASE -32 / +32");
  SMS_printatXY(1, 22, "STRAIGHT BARS: THE WRITES");
  SMS_printatXY(1, 23, "LAND ON THE LINE THEY ARE FOR");

  SMS_initSprites();
  SMS_copySpritestoSAT();
  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
  SMS_setLineInterruptHandler(lineHandler);
  SMS_setLineCounter(255);
  /* the line interrupt stays off here: the VBlank hook turns it on for the
     frames that run a chain, and each run turns it off as it ends - both
     writing register 0 directly (isr_timing.s, TT_REG0_*), so nothing past
     this point may change register 0 through SMSlib */

  buildTable();
  updateSettings();
  drawSettings();
  SMS_setFrameInterruptHandler(tt_vblank);  /* arms every frame's chain */
  SMS_displayOn();
  SMS_waitForVBlank();

  for (;;) {
    tt_frameStart();

    /* the VBlank, with this frame's chain armed by the hook: two status
       rows - always two, so that every frame's VBlank costs the same */
    SMS_loadTileMap(0, flushRow, status[flushRow], 64);
    flushRow = (flushRow + 1) & 3;
    SMS_loadTileMap(0, flushRow, status[flushRow], 64);
    flushRow = (flushRow + 1) & 3;

    /* input, for the next frame */
    kp = SMS_getKeysPressed();
    dir = SMS_getKeysHeld() & (PORT_A_KEY_UP | PORT_A_KEY_DOWN | PORT_A_KEY_LEFT | PORT_A_KEY_RIGHT);
    changed = poked;
    poked = 0;
    if (baseline) {
      if (kp & PORT_A_KEY_1) {
        mode = (mode + 1) % MODES;
        changed = 1;
      }
      if (kp & PORT_A_KEY_2) {
        load ^= 1;
        changed = 1;
      }
      if (!dir) {
        held = 0;
      } else {
        if (held == 0 || (held >= 16 && (held & 3) == 0)) {
          step(dir);
          changed = 1;
        }
        if (held != 255)
          ++held;
      }
    }
    if (changed) {
      updateSettings();
      drawSettings();
      frames = 0;
      sum = 0;
      settle = 2;                           /* this frame draws, the next runs as it was */
    }

    /* the cost every AVERAGE frames: the cycles the load lost against the
       baseline, over the whole frame's - leaving out the frames that did
       more than the rest */
    if (!load) {
      if (settle) {
        --settle;
      } else {
        sum += iters;
        if (++frames == AVERAGE) {
          iters = (unsigned int)(sum / AVERAGE);
          if (!baseline) {
            baseline = iters;
            pal = baseline > PAL_TURNS;
            mode = MODE_HALT;
            updateSettings();
            drawSettings();
            settle = 2;
          } else {
            cycles = (unsigned long)(iters < baseline ? baseline - iters : 0) * TURN_CYCLES;
            frameTenths = (unsigned int)(cycles * 1000 / (pal ? PAL_FRAME : NTSC_FRAME));
            lineTenths = mode == MODE_OFF ? 0 :
                (unsigned int)((unsigned long)frameTenths * 32 / runLines[mode]);
            drawCost();
            settle = 1;                     /* this frame draws */
          }
          frames = 0;
          sum = 0;
        }
      }
    }

    /* and the load, to the next VBlank */
    VDPBlank = 0;
    if (load)
      tt_haltFrame();
    else
      iters = tt_busyFrame();
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(1,0,"GSXLib","GSXLib line timing","where a scroll written from a line interrupt lands - HALT, CYCLES and LINE IRQ, phase by phase");
