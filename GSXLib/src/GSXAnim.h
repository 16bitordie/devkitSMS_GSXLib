/* **************************************************
   GSXLib animation - tile and palette animations

   Plays an animation table - the format of ANIMATION.md
   section 3, the one an editor exports: tiles whose
   pattern changes in VRAM (every place the map shows
   them changes at once) and palette entries whose
   colour changes in CRAM, frame after frame. In the
   VBlank it writes the tiles whose pattern changed and
   nothing else, up to a budget the game sets: what
   doesn't fit is written at the next VBlank.

   Needs nothing else of GSXLib: link GSXAnim.lib (only
   what is used is linked), and see ANIMATION.md
   section 4 for the frame loop.
   ************************************************** */

#ifndef GSXANIM_H_
#define GSXANIM_H_

/* a table's first byte: version 1 */
#define GSL_ANIM_VERSION        0xA1
/* tile animations a table holds at the most */
#define GSL_ANIM_TILE_MAX       16
/* palette animations a table holds at the most */
#define GSL_ANIM_PALETTE_MAX    8
/* tiles all its tile animations drive together at the most */
#define GSL_ANIM_TILES_MAX      64
/* palette entries one palette animation drives at the most */
#define GSL_ANIM_ENTRIES_MAX    16

/* an animation's flags (ANIMATION.md section 3) */
#define GSL_ANIM_ONCE           0x01    /* its turn is made once */
#define GSL_ANIM_BY_GAME        0x02    /* it waits until GSL_animLaunch */
#define GSL_ANIM_SHOWN          0x04    /* its first frame is there already */

/* what GSL_animInit returns */
#define GSL_ANIM_OK             0
#define GSL_ANIM_BAD_VERSION    1   /* not a version 1 animation table */
#define GSL_ANIM_BAD_COUNT      2   /* more tile or palette animations than
                                       GSL_ANIM_TILE_MAX or GSL_ANIM_PALETTE_MAX */
#define GSL_ANIM_TOO_MANY_TILES 3   /* the tile animations drive more than
                                       GSL_ANIM_TILES_MAX tiles together */
#define GSL_ANIM_BAD_ANIMATION  4   /* an animation with no tiles or entries, or
                                       too many, no steps or a step of 0 ticks,
                                       runs that don't add up to its entries, or
                                       a flag that doesn't exist */

/* set the animations of a table up, the tileset's first tile loaded at VRAM
   tile firstTile. Every animation shows its first frame: the ones without
   GSL_ANIM_SHOWN are written by the first GSL_animVBlank calls. Doesn't touch
   the VDP. Returns GSL_ANIM_OK, or what is wrong - and then plays nothing.
   The table must stay mapped while the animations play: frames are read from
   it as they come */
unsigned char GSL_animInit (const void *table, unsigned int firstTile);

/* every running animation a tick on, once a frame: what changes is written
   by the next GSL_animVBlank */
void GSL_animUpdate (void);

/* in the VBlank: the colours of the palette animations whose frame changed,
   and tiles up to budget - each animation's whole, in the order they changed,
   counting its tiles and one more (N tiles of an animation take N + 1 of the
   budget: what it takes in cycles is then bounded, ANIMATION.md section 5);
   one that doesn't fit waits for the next VBlank, first in line (section 4).
   A budget of 0 writes the colours alone. Returns the tiles still waiting: 0,
   everything is shown. Runs with interrupts disabled, and puts them back as
   it found them */
unsigned char GSL_animVBlank (unsigned char budget);

/* start an animation, by its number in the table (the tile animations, then
   the palette ones), from the next tick as from tick 0: one the game starts,
   or one that started on its own, over */
void GSL_animLaunch (unsigned char animation);

#endif /* GSXANIM_H_ */
