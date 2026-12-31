/* GSXLib background viewer - template ROM for editor integration.
 *
 * This program never changes: the background data is *patched* into the
 * ROM file by the editor at fixed offsets (no compiler needed at preview
 * time). See VIEWER.md for the patch contract.
 *
 * ROM layout (64 KB):
 *   bank 0     viewer code (this program + GSXLib + GSXStrips + GSXAnim +
 *              SMSlib: all of it, so that slot 1 is free for bank 3)
 *   bank 1     the SEGA and SDSC headers only
 *   bank 2     metatile definitions, mapped in slot 2 from the start
 *   bank 3     descriptor + BG/sprite palettes + tiles + scrolltable
 *              [+ strip table] [+ animation table], mapped in slot 1 from
 *              the start: read where they are, the scrolltable too
 *
 * Use the D-Pad to scroll around (hold button 1 for 8px/frame turbo).
 * With a strip table (data version 3; the table either version, PARALLAX.md
 * section 5) the screen's strips scroll each their own way (GSXStrips): the
 * window then stays at the top of the map, and 8 px short of its right
 * edge. Linked with crt0_strips (the strips' interrupt dispatch).
 * With an animation table (data version 4, ANIMATION.md section 3) its tiles
 * and colours animate (GSXAnim): the colours a VBlank changes, and as many
 * tiles as the rest of the VBlank has room for (anim_budget, from the V
 * counter); button 2 launches the animations one by one (the ones the game
 * starts wait for it).
 */

#include "SMSlib.h"
#include "GSXLib.h"
#include "GSXStrips.h"
#include "GSXAnim.h"

#ifndef VIEWER_MT
#define VIEWER_MT 2                 /* metatile size variant, set by the Makefile */
#endif

#define XSTR(s) STR(s)
#define STR(s) #s

/* bank 3, in slot 1 */
#define BANK3_DESCRIPTOR    ((const unsigned char *)0x4000)
#define BANK3_BG_PALETTE    ((const void *)0x4010)
#define BANK3_SPR_PALETTE   ((const void *)0x4020)
#define BANK3_TILES         ((const unsigned char *)0x4030)

/* bank 2, in slot 2 */
#define METATILE_DEFS       ((void *)0x8000)

#define SCROLLTABLE_MAX     4109    /* 13-byte header + up to 4096 map cells */

/* descriptor byte 8 (data version 3 on) */
#define FLAG_STRIPS         0x01    /* a strip table follows the scrolltable */
#define FLAG_LOCK_Y         0x02    /* the window stays at the top of the map */
#define FLAG_ANIMATIONS     0x04    /* an animation table follows (data version 4) */

/* the animations' budget (GSL_animVBlank's): what is left of the VBlank when
   the tiles are written, in units of ANIM_UNIT cycles at the most - a tile, or
   an animation (ANIMATION.md section 5) */
#define ANIM_UNIT           720
#define ANIM_FIXED          500     /* GSL_animVBlank's own (~290), and anim_budget's after the V counter */
#define VBLANK_LINES        70      /* NTSC: lines 192 to 261 */

#define SCREEN_WIDTH    256
#define SCREEN_HEIGHT   192
#define STRIPS_MARGIN   8           /* PARALLAX.md section 3 */

unsigned char strips_answer;        /* GSL_stripsInit's (and for headless checks) */
unsigned char anim_answer;          /* GSL_animInit's */
unsigned char anim_count;           /* the animations: 0, none */
unsigned char anim_next;            /* the one button 2 launches next */
unsigned char anim_budgets[VBLANK_LINES];   /* the budget with so many lines of the VBlank left */

/* what GSL_stripsInit's answers mean */
static const unsigned char *const strips_errors[] = {
  "", "STRIPS: BAD COUNT", "STRIPS: BAD LINES", "STRIPS: BAD MODE OR FLAG",
  "STRIPS: BAD WAVE", "STRIPS: TOO MANY", "STRIPS: NO CRT0_STRIPS",
  "STRIPS: BAD COLORS"};

/* what GSL_animInit's answers mean */
static const unsigned char *const anim_errors[] = {
  "", "ANIMATIONS: BAD VERSION", "ANIMATIONS: BAD COUNT", "ANIMATIONS: TOO MANY TILES",
  "ANIMATIONS: BAD ANIMATION"};

void fatal (const unsigned char *msg)
{
  SMS_autoSetUpTextRenderer();
  SMS_printatXY(2, 10, "GSXLIB VIEWER MT" XSTR(VIEWER_MT));
  SMS_printatXY(2, 12, msg);
  for (;;) ;
}

/* where the code ends: the start of its last area, from the linker */
unsigned int codeEnd (void) __naked
{
  __asm
    ld de, #s__GSFINAL
    ret
  __endasm;
}

/* the strips run: there is a strip below the playfield's, or the
   playfield's has a value a line (a gradient or a wave, version 2) */
unsigned char stripsRun (const unsigned char *t)
{
  if (t[0] != GSL_STRIPS_V2) return t[0] > 1;
  return t[1] > 1 || (t[3] & (GSL_STRIP_GRADIENT | GSL_STRIP_WAVE));
}

void anim_setUpBudgets (void)
{
  unsigned char n;
  unsigned int c;
  for (n = 0; n < VBLANK_LINES; n++) {
    c = n * 228;
    anim_budgets[n] = (c > ANIM_FIXED) ? (c - ANIM_FIXED) / ANIM_UNIT : 0;
  }
}

/* the budget for the rest of the VBlank, from the V counter. NTSC reads lines
   192 to 218 as 0xC0 to 0xDA and lines 219 to 261 as 0xD5 to 0xFF: a value
   read both ways is taken as the later line, and the line it is on as gone
   (a PAL console's VBlank is longer: it gets less than it has). Before line
   192 the display is on: nothing */
unsigned char anim_budget (void)
{
  unsigned char v = SMS_getVCount();
  if (v < 0xC0)
    return 0;
  return anim_budgets[(v < 0xD5) ? 261 - v : 255 - v];
}

void main (void)
{
  unsigned int ks, kp, pos, room, tiles_size, st_size, margin;
  unsigned char flags, lockY, run = 0;
  signed char dx, dy, speed;
  const unsigned char *src;

  SMS_displayOff();
  SMS_VRAMmemsetW(0, 0x0000, 16384);            /* clear VRAM */

  /* the data banks, mapped for good: bank 3 in slot 1, where bank 1 was (the
     code must all be in bank 0), the metatile definitions in slot 2 */
  if (codeEnd() >= 0x4000)
    fatal("CODE PAST BANK 0");
  ROM_bank_to_be_mapped_on_slot1 = 3;
  SMS_mapROMBank(2);

  if (BANK3_DESCRIPTOR[0] != 'G' || BANK3_DESCRIPTOR[1] != 'S' ||
      BANK3_DESCRIPTOR[2] != 'X' || BANK3_DESCRIPTOR[3] != 'V')
    fatal("NO DATA - PATCH THIS ROM");
  if (BANK3_DESCRIPTOR[4] < 2 || BANK3_DESCRIPTOR[4] > 4)
    fatal("UNSUPPORTED DATA VERSION");
  if (BANK3_DESCRIPTOR[5] != VIEWER_MT)
    fatal("METATILE SIZE MISMATCH");

  tiles_size = BANK3_DESCRIPTOR[6] | (BANK3_DESCRIPTOR[7] << 8);
  flags = (BANK3_DESCRIPTOR[4] >= 3) ? BANK3_DESCRIPTOR[8] : 0;

  SMS_loadBGPalette(BANK3_BG_PALETTE);
  SMS_loadSpritePalette(BANK3_SPR_PALETTE);
  SMS_loadTiles(BANK3_TILES, 0, tiles_size);

  /* the scrolltable, read where it is (self-describing: a 13-byte header
     whose first word is the map body size) */
  src = BANK3_TILES + tiles_size;
  st_size = (src[0] | (src[1] << 8)) + 13;
  if (st_size > SCROLLTABLE_MAX)
    fatal("SCROLLTABLE TOO BIG");
  GSL_initializeMap(src, METATILE_DEFS);
  src += st_size;

  /* the strip table after it, with the window at x 0: scrolled from the line
     interrupt from the first VBlank on. The playfield alone runs nothing */
  if (flags & FLAG_STRIPS) {
    strips_answer = GSL_stripsInit(src, 0);
    if (strips_answer != GSL_STRIPS_OK)
      fatal(strips_errors[strips_answer]);
    run = stripsRun(src);
    src += GSL_stripsTableSize(src);
  }

  /* and the animation table after them: the tiles loaded at tile 0 */
  if (flags & FLAG_ANIMATIONS) {
    anim_answer = GSL_animInit(src, 0);
    if (anim_answer != GSL_ANIM_OK)
      fatal(anim_errors[anim_answer]);
    anim_count = src[1] + src[2];
  }

  GSL_positionWindow(0, 0);
  GSL_refreshVDP();

  margin = run ? STRIPS_MARGIN : 0;
  lockY = run || (flags & FLAG_LOCK_Y);

  /* every animation's first frame, now, with the display off */
  if (anim_count) {
    while (GSL_animVBlank(255)) ;
    anim_setUpBudgets();
  }

  /* hide the leftmost column, where the incoming tiles appear */
  SMS_VDPturnOnFeature(VDPFEATURE_HIDEFIRSTCOL);
  SMS_displayOn();

  for (;;) {
    /* active display: read input and decide how much to scroll,
       keeping the window inside the map boundaries */
    ks = SMS_getKeysStatus();
    kp = SMS_getKeysPressed();
    speed = (ks & PORT_A_KEY_1) ? 8 : 1;
    if ((kp & PORT_A_KEY_2) && anim_count) {
      GSL_animLaunch(anim_next);
      if (++anim_next == anim_count)
        anim_next = 0;
    }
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
    if (anim_count) {
      GSL_animVBlank(0);           /* the colours: they take no budget */
      GSL_animVBlank(anim_budget());   /* the tiles the rest of the VBlank has room for */
      GSL_animUpdate();            /* a tick on: shown from the next VBlank */
    }
  }
}

SMS_EMBED_SEGA_ROM_HEADER(9999,0);
SMS_EMBED_SDSC_HEADER_AUTO_DATE(4,0,"GSXLib","GSXLib background viewer MT" XSTR(VIEWER_MT),"patchable background preview ROM for editor integration");
