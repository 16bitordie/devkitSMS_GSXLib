/* **************************************************
   GSXLib strips - raster parallax over a GSXLib map

   The screen as horizontal strips of tile rows, each
   scrolled sideways its own way by the VDP's line
   interrupt: the strip model of PARALLAX.md, run from
   a strip table in the format of its section 5 (the
   one an editor exports), modes 0, 1 and 2.

   Link GSXStrips.lib (only what is used is linked)
   and see PARALLAX.md section 7 for the frame loop.
   ************************************************** */

#ifndef GSXSTRIPS_H_
#define GSXSTRIPS_H_

/* strips a table holds at the most */
#define GSL_STRIPS_MAX          8

/* what GSL_stripsInit returns */
#define GSL_STRIPS_OK           0
#define GSL_STRIPS_BAD_COUNT    1   /* no strips, or more than GSL_STRIPS_MAX */
#define GSL_STRIPS_BAD_ROWS     2   /* the first strip not on row 0, the rows not
                                       ascending, or a strip below the screen */
#define GSL_STRIPS_BAD_MODE     3   /* a mode other than 0, 1 or 2 */

/* set the strips up from a strip table (PARALLAX.md section 5: the strip
   count, then per strip its first tile row, its mode and its 8.8 speed),
   with the window at x. It can sit in any bank: it is only read now.
   Touches the VDP for the line counter only; the line interrupt starts at
   the first GSL_stripsVBlank. A table with a single strip is the
   playfield alone: nothing to run, and the other calls do nothing.
   Returns GSL_STRIPS_OK, or what is wrong with the table */
unsigned char GSL_stripsInit (const void *table, unsigned int x);

/* move the strips on to the window's x after the frame's GSL_scroll
   (and the drifting ones on by a frame). Once a frame, during active
   display: it shows from the next GSL_stripsVBlank, which is when
   GSL_VBlank puts that x on the screen. The window moves 8 px a frame
   at the most; more is taken as a jump */
void GSL_stripsUpdate (unsigned int x);

/* every VBlank, straight after GSL_VBlank and with interrupts enabled:
   the top strip's scroll, and the line interrupt started on the frame */
void GSL_stripsVBlank (void);

/* no line interrupt until the next GSL_stripsVBlank. Call it before
   writing to the VDP outside the VBlank (GSL_refreshVDP...): the line
   interrupt writes the VDP's registers, which sends those writes
   elsewhere */
void GSL_stripsPause (void);

/* the line interrupt handler, for SMSlib's ISR. GSL_stripsInit installs
   it (SMS_setLineInterruptHandler): no need to call it */
void GSL_stripsLineHandler (void);

/* the strips own ISR: link crt0_strips.rel in place of crt0_sms.rel and the
   IRQ vector jumps here. It takes the strips line interrupts itself, 44
   cycles cheaper each, the scroll written at the same moment, and hands
   every other interrupt to SMSlib's SMS_isr. Never call it */
void GSL_stripsISR (void);

#endif /* GSXSTRIPS_H_ */
