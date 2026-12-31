/* The tests button 1 goes through: the settings each starts with, and what
   Emulicious shows. A console is asked whether it shows the same. */
const Test tests[] = {
  /* method, colours, a line, phase, sync, sprites, move, what to see */
  {RULER_COLOR,   1, 3,  94, 1, 0, 0, "A YELLOW STAIRCASE"},
  {RULER_DISPLAY, 1, 3,  94, 1, 0, 0, "A GREEN SLOPE"},
  {OUTI,          3, 3, 203, 1, 0, 0, "BLUE, THEN YELLOW: CLEAN"},
  {OUTI,          3, 3, 203, 1, 1, 0, "SPRITES RED, THEN WHITE"},
  {OUTI,          4, 3, 200, 1, 0, 0, "BLUE SPECKS AT THE LEFT"},
  {OUTI,         14, 3, 203, 1, 0, 0, "BLUE LINES LEFT DOWN BELOW"},
  {LINES,        12, 3, 203, 1, 0, 0, "4 LINES FROM BLUE TO YELLOW"},
  {BLANK,         9, 3, 196, 1, 0, 0, "ONE GREEN LINE BETWEEN"},
  {BLANK,         9, 3, 196, 0, 1, 1, "THE GREEN LINE MOVING"},
  {APART,         6, 2, 198, 1, 0, 0, "3 LINES FROM BLUE TO YELLOW"},
  {BLANK_APART,   4, 3, 196, 1, 0, 0, "ONE GREEN LINE BETWEEN"},
  /* the maps: a photo of each */
  {MAP_COLORS,    3, 16, 172, 1, 0, 0, "GOOD ROWS: YELLOW WHITE RED"},
  {MAP_COLORS,    3, 16, 204, 1, 0, 0, "GOOD ROWS: YELLOW WHITE RED"},
  {MAP_COLORS,    3, 20, 172, 1, 0, 0, "GOOD ROWS: YELLOW WHITE RED"},
  {MAP_COLORS,    3, 20, 204, 1, 0, 0, "GOOD ROWS: YELLOW WHITE RED"},
  {MAP_DISPLAY,   1, 3, 172, 1, 0, 0, "GOOD ROWS: 8 SPRITES"},
  {MAP_DISPLAY,   1, 3, 204, 1, 0, 0, "GOOD ROWS: 8 SPRITES"},
};
#define TESTS (sizeof(tests) / sizeof(tests[0]))
#ifndef START_TEST
#define START_TEST 0
#endif
