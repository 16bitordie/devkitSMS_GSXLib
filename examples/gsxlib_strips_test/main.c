/* GSXStrips test: the strips runtime over a set of strip tables.
 *
 * A checking ROM for GSXStrips (GSXLib/src/GSXStrips.c): version 1 tables
 * and version 2 ones - strips on any line, gradients in each mode, waves and
 * tapered waves, a value every line or every 2 - over a plain pattern of bars, with the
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

/* a lake: the stage's speed at the shore to half as fast again by the bottom,
   its lines swaying from nothing to 4 px */
static const unsigned char t_lake[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  168, GSL_STRIP_GRADIENT | GSL_STRIP_WAVE | GSL_STRIP_TAPER | 0, W(0x0100), W(0x0176), 0, 12, W(0x0020), 4};

/* a tapered wave on a strip that drifts, 5 px to nothing, its crests up, a
   value every 2 lines */
static const unsigned char t_taperUp[] = {GSL_STRIPS_V2, 3,
  0, 0, W(0x0100),
  40, GSL_STRIP_WAVE | GSL_STRIP_TAPER | GSL_STRIP_HALF | 1, W(0x0040), 5, 20, W(-0x0060), 0,
  104, 0, W(0x0100)};

/* two of them: one from line 0, its crests a third of a turn a frame, the
   other, under a gradient, so fast up that the shorter way round is down */
static const unsigned char t_taperTwo[] = {GSL_STRIPS_V2, 4,
  0, GSL_STRIP_WAVE | GSL_STRIP_TAPER | 0, W(0x0080), 3, 10, W(0x0300), 0,
  20, 0, W(0x0100),
  100, GSL_STRIP_GRADIENT | GSL_STRIP_WAVE | GSL_STRIP_TAPER | 2, W(0x0020), W(-0x0100), 0, 8, W(-0x0500), 12,
  120, 0, W(0x0100)};

/* beside a plain wave, which leaves it half the room - all of it taken, 0 to
   9 px on 19 lines -: the plain one first, and after */
static const unsigned char t_taperPlain[] = {GSL_STRIPS_V2, 5,
  0, 0, W(0x0100),
  30, GSL_STRIP_WAVE | 0, W(0x00C0), 4, 16, W(0x0040),
  60, 0, W(0x0100),
  140, GSL_STRIP_WAVE | GSL_STRIP_TAPER | 0, W(0x0100), 0, 24, W(0x0050), 9,
  159, 0, W(0x0100)};
static const unsigned char t_plainTaper[] = {GSL_STRIPS_V2, 4,
  0, 0, W(0x0100),
  30, GSL_STRIP_WAVE | GSL_STRIP_TAPER | GSL_STRIP_HALF | 0, W(0x00C0), 6, 16, W(-0x0040), 1,
  60, 0, W(0x0100),
  140, GSL_STRIP_WAVE | 2, W(0x0020), 3, 24, W(0x0050)};

/* the whole room, to the byte: 0 to 4 px on 89 lines */
static const unsigned char t_taperMost[] = {GSL_STRIPS_V2, 3,
  0, 0, W(0x0100),
  100, GSL_STRIP_WAVE | GSL_STRIP_TAPER | 0, W(0x0100), 0, 24, W(0x00A0), 4,
  189, 0, W(0x0100)};

/* the tallest, and one that stands still: from 31 px to 30 on 2 lines, and
   from 2 px to 3 under a gradient, its crests at no speed */
static const unsigned char t_taperStill[] = {GSL_STRIPS_V2, 5,
  0, 0, W(0x0100),
  20, GSL_STRIP_WAVE | GSL_STRIP_TAPER | 0, W(0x0100), 31, 255, W(0x7FFF), 30,
  22, 0, W(0x0100),
  110, GSL_STRIP_GRADIENT | GSL_STRIP_WAVE | GSL_STRIP_TAPER | 0, W(0x0100), W(0x0080), 2, 7, W(0x0000), 3,
  150, 0, W(0x0100)};

/* a tapered wave of one value: none at all, and a gradient's of one line */
static const unsigned char t_taperOne[] = {GSL_STRIPS_V2, 5,
  0, 0, W(0x0100),
  50, GSL_STRIP_WAVE | GSL_STRIP_TAPER | GSL_STRIP_HALF | 0, W(0x0080), 4, 16, W(0x0010), 8,
  52, 0, W(0x0100),
  90, GSL_STRIP_GRADIENT | GSL_STRIP_WAVE | GSL_STRIP_TAPER | 0, W(0x0040), W(0x0100), 9, 16, W(0x0010), 0,
  91, 0, W(0x0100)};

/* colours: a playfield with water, three colours of one line; the top strip's,
   what the VBlank puts back */
static const unsigned char t_water[] = {GSL_STRIPS_V2, 2,
  0, GSL_STRIP_COLORS | 0, W(0x0100), 1, 1, 0x3F, 0x20, 0x00,
  96, GSL_STRIP_COLORS | 0, W(0x0100), 1, 1, 0x3C, 0x30, 0x10};

/* two colours: each cut by itself, the interrupt as it comes, but the one on
   line 80, under a strip with a value a line */
static const unsigned char t_pairs[] = {GSL_STRIPS_V2, 5,
  0, GSL_STRIP_COLORS | 0, W(0x0100), 1, 1, 0x3F, 0x20, 0x00,
  30, GSL_STRIP_COLORS | 0, W(0x0080), 1, GSL_COLORS_TWO | 1, 0x0F, 0x01, 0x00,
  60, GSL_STRIP_COLORS | GSL_STRIP_WAVE | GSL_STRIP_HALF | 0, W(0x0100), 3, 16, W(0x0040),
    1, GSL_COLORS_TWO | 1, 0x3C, 0x10, 0x00,
  80, GSL_STRIP_COLORS | GSL_STRIP_WAVE | 1, W(0x0040), 4, 20, W(0x0020), 1, GSL_COLORS_TWO | 1, 0x33, 0x11, 0x00,
  100, GSL_STRIP_COLORS | 0, W(0x0100), 1, GSL_COLORS_TWO | 1, 0x3F, 0x20, 0x00};

/* stairs: three lines and two, on strips with a value a line and every 2, the
   scroll of each line written on the way, sprites' colours too */
static const unsigned char t_stairs[] = {GSL_STRIPS_V2, 4,
  0, GSL_STRIP_COLORS | 0, W(0x0100), 4, 1, 0x3F, 0x20, 0x00, 4, 0x03, 0x02, 0x01, 17, 0x0F, 0x0C, 0x08, 29, 1, 2, 3,
  70, GSL_STRIP_COLORS | GSL_STRIP_WAVE | 0, W(0x0100), 4, 32, W(-0x0060),
    3, 1, 0x3C, 0x30, 0x10, 4, 0x33, 0x22, 0x11, 17, 0x3F, 0x2A, 0x15,
  110, GSL_STRIP_COLORS | GSL_STRIP_GRADIENT | GSL_STRIP_HALF | 1, W(0x0200), W(0x0020),
    2, 1, 0x0C, 0x08, 0x04, 29, 0x3F, 0x3F, 0x3F,
  150, GSL_STRIP_COLORS | 0, W(0x0100), 4, 1, 0x3F, 0x20, 0x00, 4, 0x03, 0x02, 0x01, 17, 0x0F, 0x0C, 0x08, 29, 1, 2, 3};

/* one run: foam two lines tall over the water, and a strip with no colours
   that starts on its lines; then cuts three lines apart, the closest two by
   themselves can be */
static const unsigned char t_foam[] = {GSL_STRIPS_V2, 7,
  0, GSL_STRIP_COLORS | 0, W(0x0100), 2, 1, 0x3F, 0x20, 0x00, 4, 0x03, 0x00, 0x00,
  100, GSL_STRIP_COLORS | 0, W(0x0100), 1, 1, 0x3F, 0x3F, 0x3F,
  102, GSL_STRIP_COLORS | GSL_STRIP_WAVE | 0, W(0x0100), 2, 24, W(0x0040), 2, 1, 0x3C, 0x30, 0x10, 4, 0x30, 0x00, 0x00,
  103, 1, W(0x0080),
  140, GSL_STRIP_COLORS | 0, W(0x0040), 1, 1, 0x0F, 0x01, 0x02,
  144, GSL_STRIP_COLORS | 0, W(0x0080), 1, 1, 0x3F, 0x11, 0x12,
  148, GSL_STRIP_COLORS | 0, W(0x0100), 1, 1, 0x3F, 0x21, 0x22};

/* the first line a cut can be on, with strips on every line above it, and the
   last: the bottom one */
static const unsigned char t_cutEdges[] = {GSL_STRIPS_V2, 6,
  0, GSL_STRIP_COLORS | 0, W(0x0040), 1, 1, 0x3F, 0x20, 0x00,
  1, 0, W(0x0080),
  2, 1, W(0x0100),
  3, 2, W(0x0030),
  4, GSL_STRIP_COLORS | 0, W(0x0100), 1, 1, 0x3C, 0x30, 0x10,
  191, GSL_STRIP_COLORS | 0, W(0x0080), 1, GSL_COLORS_TWO | 1, 0x0F, 0x01, 0x10};

/* the most: every colour of the palette, twice, and a run to the bottom */
static const unsigned char t_cutMost[] = {GSL_STRIPS_V2, 4,
  0, GSL_STRIP_COLORS | 0, W(0x0100), 11, 0, 0, 0x3F, 0x20, 3, 0, 0x03, 0, 6, 1, 2, 3, 9, 4, 5, 6, 12, 7, 8, 9,
    15, 10, 11, 12, 18, 13, 14, 15, 21, 16, 17, 18, 24, 19, 20, 21, 27, 22, 23, 24, 29, 24, 25, 26,
  60, GSL_STRIP_COLORS | GSL_STRIP_WAVE | 0, W(0x0100), 4, 32, W(-0x0060),
    11, 0, 1, 0x3C, 0x30, 3, 0, 0x33, 0, 6, 11, 12, 13, 9, 14, 15, 16, 12, 17, 18, 19,
    15, 20, 21, 22, 18, 23, 24, 25, 21, 26, 27, 28, 24, 29, 30, 31, 27, 32, 33, 34, 29, 34, 35, 36,
  120, GSL_STRIP_COLORS | 0, W(0x0100),
    11, 0, 0, 0x3F, 0x20, 3, 0, 0x03, 0, 6, 1, 2, 3, 9, 4, 5, 6, 12, 7, 8, 9,
    15, 10, 11, 12, 18, 13, 14, 15, 21, 16, 17, 18, 24, 19, 20, 21, 27, 22, 23, 24, 29, 24, 25, 26,
  185, GSL_STRIP_COLORS | 0, W(0x0080), 7, 1, 1, 2, 3, 1, 4, 5, 6, 1, 7, 8, 9, 1, 10, 11, 12, 1, 13, 14, 15,
    1, 16, 17, 18, 1, 0x0F, 0x01, 0x02};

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
  0, 0x80, W(0x0100)};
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

/* refused, a tapered wave: no wave, no amplitude at either end, 32 px at the
   last line, three waves with it, a byte more than the room, the same beside
   a plain wave (which ends on line 110: the room is all that is over), 128
   values */
static const unsigned char t_taperBare[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  50, GSL_STRIP_GRADIENT | GSL_STRIP_TAPER, W(0x0100), W(0x0080)};
static const unsigned char t_taperFlat[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  50, GSL_STRIP_WAVE | GSL_STRIP_TAPER, W(0x0100), 0, 16, W(0x0010), 0};
static const unsigned char t_taperBig[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  50, GSL_STRIP_WAVE | GSL_STRIP_TAPER, W(0x0100), 0, 16, W(0x0010), 32};
static const unsigned char t_taper3[] = {GSL_STRIPS_V2, 4,
  0, 0, W(0x0100),
  50, GSL_STRIP_WAVE | GSL_STRIP_TAPER, W(0x0100), 0, 16, W(0x0010), 4,
  60, GSL_STRIP_WAVE, W(0x0100), 4, 16, W(0x0010),
  70, GSL_STRIP_WAVE | GSL_STRIP_TAPER, W(0x0100), 4, 16, W(0x0010), 0};
static const unsigned char t_taperFull[] = {GSL_STRIPS_V2, 3,
  0, 0, W(0x0100),
  100, GSL_STRIP_WAVE | GSL_STRIP_TAPER, W(0x0100), 0, 24, W(0x0010), 5,
  174, 0, W(0x0100)};
static const unsigned char t_taperBeside[] = {GSL_STRIPS_V2, 5,
  0, 0, W(0x0100),
  50, GSL_STRIP_WAVE | GSL_STRIP_TAPER, W(0x0100), 0, 24, W(0x0010), 3,
  98, 0, W(0x0100),
  100, GSL_STRIP_WAVE, W(0x0100), 4, 16, W(0x0010),
  110, 0, W(0x0100)};
static const unsigned char t_taperLong[] = {GSL_STRIPS_V2, 2,
  0, GSL_STRIP_WAVE | GSL_STRIP_TAPER, W(0x0100), 0, 24, W(0x0010), 1,
  128, 0, W(0x0100)};

/* refused, the colours: the top strip with none; a cut on line 3; no lines of
   them; 12; an entry past the palette, one with a bit it has not; two colours
   on a strip of two lines, and on the top one; a cut before the last line of
   the one above, and one past the bottom; more than there is room for */
#define TOP_COLORS  0, GSL_STRIP_COLORS | 0, W(0x0100), 1, 1, 0x3F, 0x20, 0x00
#define LINE_COLORS 1, 1, 2, 3
static const unsigned char t_colNoTop[] = {GSL_STRIPS_V2, 2,
  0, 0, W(0x0100),
  50, GSL_STRIP_COLORS | 0, W(0x0100), 1, LINE_COLORS};
static const unsigned char t_colLine3[] = {GSL_STRIPS_V2, 2,
  TOP_COLORS,
  3, GSL_STRIP_COLORS | 0, W(0x0100), 1, LINE_COLORS};
static const unsigned char t_colNone[] = {GSL_STRIPS_V2, 2,
  TOP_COLORS,
  50, GSL_STRIP_COLORS | 0, W(0x0100), 0};
static const unsigned char t_col12[] = {GSL_STRIPS_V2, 2,
  TOP_COLORS,
  50, GSL_STRIP_COLORS | 0, W(0x0100), 12, LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS,
    LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS};
static const unsigned char t_col30[] = {GSL_STRIPS_V2, 2,
  TOP_COLORS,
  50, GSL_STRIP_COLORS | 0, W(0x0100), 1, 30, 1, 2, 3};
static const unsigned char t_colBit[] = {GSL_STRIPS_V2, 2,
  TOP_COLORS,
  50, GSL_STRIP_COLORS | 0, W(0x0100), 1, 0x21, 1, 2, 3};
static const unsigned char t_colTwo2[] = {GSL_STRIPS_V2, 2,
  TOP_COLORS,
  50, GSL_STRIP_COLORS | 0, W(0x0100), 2, GSL_COLORS_TWO | 1, 1, 2, 3, LINE_COLORS};
static const unsigned char t_colTwoTop[] = {GSL_STRIPS_V2, 2,
  0, GSL_STRIP_COLORS | 0, W(0x0100), 1, GSL_COLORS_TWO | 1, 0x3F, 0x20, 0x00,
  50, 0, W(0x0080)};
static const unsigned char t_colClose[] = {GSL_STRIPS_V2, 3,
  TOP_COLORS,
  50, GSL_STRIP_COLORS | 0, W(0x0100), 3, LINE_COLORS, LINE_COLORS, LINE_COLORS,
  52, GSL_STRIP_COLORS | 0, W(0x0100), 1, LINE_COLORS};
static const unsigned char t_colBottom[] = {GSL_STRIPS_V2, 2,
  TOP_COLORS,
  190, GSL_STRIP_COLORS | 0, W(0x0100), 3, LINE_COLORS, LINE_COLORS, LINE_COLORS};
#define TEN_LINES  10, LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS, LINE_COLORS, \
  LINE_COLORS, LINE_COLORS, LINE_COLORS
static const unsigned char t_colFull[] = {GSL_STRIPS_V2, 6,
  TOP_COLORS,
  20, GSL_STRIP_COLORS | 0, W(0x0100), TEN_LINES,
  40, GSL_STRIP_COLORS | 0, W(0x0100), TEN_LINES,
  60, GSL_STRIP_COLORS | 0, W(0x0100), TEN_LINES,
  80, GSL_STRIP_COLORS | 0, W(0x0100), TEN_LINES,
  100, GSL_STRIP_COLORS | 0, W(0x0100), TEN_LINES};

/* the playfield alone: nothing to run */
static const unsigned char t_alone[] = {1, 0, 0, W(0x0100)};

const unsigned char *const tables[] = {
  t_v1, t_v1modes, t_slices, t_gradCam, t_gradOwn, t_gradStage, t_wave,
  t_topHalf, t_line1, t_all, t_most,
  t_lake, t_taperUp, t_taperTwo, t_taperPlain, t_plainTaper, t_taperMost,
  t_taperStill, t_taperOne,
  t_water, t_pairs, t_stairs, t_foam, t_cutEdges, t_cutMost,
  t_tooMany, t_waves3, t_grads9, t_badLines, t_notTop, t_row24, t_line192,
  t_mode3, t_badFlag, t_v1flag, t_none, t_v1nine, t_v2seventeen,
  t_badWave, t_bigWave, t_shortWave,
  t_taperBare, t_taperFlat, t_taperBig, t_taper3, t_taperFull, t_taperBeside,
  t_taperLong,
  t_colNoTop, t_colLine3, t_colNone, t_col12, t_col30, t_colBit, t_colTwo2,
  t_colTwoTop, t_colClose, t_colBottom, t_colFull, t_alone};
#define TABLES (sizeof(tables) / sizeof(tables[0]))

/* ---- state (global, for headless checks) -------------------------------- */

unsigned char sel;                /* the table running */
unsigned char answer;             /* GSL_stripsInit's for it */
unsigned char manual;             /* the camera on the pad */
unsigned char poked;              /* sel changed from outside */
/* moves - some, one after the other - or a colour asked from outside, and what
   GSL_stripsMove and GSL_stripsSetColor said */
#define MOVES 3
unsigned char moveAsked, moveStrip[MOVES], moveCount[MOVES], moveLine[MOVES], moveAnswer[MOVES];
unsigned int busy;                /* a frame that takes longer: ~60 cycles each */
unsigned char colorAsked, colorStrip, colorEntry, colorValue, colorAnswer;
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
  unsigned char m;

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
    if (moveAsked) {
      for (m = 0; m != moveAsked; ++m)
        moveAnswer[m] = GSL_stripsMove(moveStrip[m], moveCount[m], moveLine[m]);
      moveAsked = 0;
    }
    GSL_stripsUpdate(camX);
    while (busy) --busy;

    SMS_waitForVBlank();
    SMS_copySpritestoSAT();
    if (colorAsked) {
      colorAnswer = GSL_stripsSetColor(colorStrip, colorEntry, colorValue);
      colorAsked = 0;
    }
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
