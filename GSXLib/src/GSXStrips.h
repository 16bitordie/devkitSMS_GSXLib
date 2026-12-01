/* **************************************************
   GSXLib strips - raster parallax over a GSXLib map

   The screen as horizontal strips, each scrolled
   sideways its own way by the VDP's line interrupt:
   the strip model of PARALLAX.md, run from a strip
   table in the format of its section 5 (the one an
   editor exports). Version 1 tables are tile rows with
   one speed each; version 2 tables start strips on any
   line and add, per strip, a gradient (a speed for its
   top line and one for its last, every line between in
   proportion), a wave - the same height all over, or
   tapered: one height on its top line and another on
   its last, in proportion too - and one value a line or
   one every 2 lines. Modes 0, 1 and 2 throughout.

   Needs crt0_strips.rel linked in place of crt0_sms.rel
   (its IRQ vector dispatches through the shadow
   registers), and so nothing else may use the shadow
   registers (exx, ex af,af') with interrupts on: GSXLib's
   GSL_VBlank puts them back; after aPLib or MBMlib, which
   don't, GSL_stripsPause (PARALLAX.md section 7).

   Link GSXStrips.lib (only what is used is linked)
   and see PARALLAX.md section 7 for the frame loop.
   ************************************************** */

#ifndef GSXSTRIPS_H_
#define GSXSTRIPS_H_

/* strips a table holds at the most (a version 1 table: 8) */
#define GSL_STRIPS_MAX          16
/* line interrupts a frame at the most: one for each line the scroll changes
   on - a strip's first, and each of a per-line strip's values */
#define GSL_STRIPS_IRQS_MAX     128
/* strips with a wave at the most */
#define GSL_STRIPS_WAVES_MAX    2
/* values (lines, or every 2) of a tapered wave at the most */
#define GSL_STRIPS_TAPER_MAX    127

/* what GSL_stripsInit returns */
#define GSL_STRIPS_OK           0
#define GSL_STRIPS_BAD_COUNT    1   /* no strips, or more than GSL_STRIPS_MAX */
#define GSL_STRIPS_BAD_ROWS     2   /* the first strip not on row (line) 0, the
                                       rest not ascending, or one off the screen */
#define GSL_STRIPS_BAD_MODE     3   /* a mode other than 0, 1 or 2, or a flag
                                       that doesn't exist */
#define GSL_STRIPS_BAD_WAVE     4   /* a wave with no amplitude or over 31 px,
                                       or a wavelength under 2 lines */
#define GSL_STRIPS_TOO_MANY     5   /* more line interrupts, waves or gradients
                                       than there is room for, or a tapered
                                       wave that does not fit (PARALLAX.md
                                       section 5) */
#define GSL_STRIPS_NO_ISR       6   /* crt0_strips.rel isn't the crt0 linked */

/* a version 2 table: GSL_STRIPS_V2, the strip count, then per strip its first
   line, its flags, its 8.8 speed, and what its flags add (PARALLAX.md
   section 5). A table that doesn't start with GSL_STRIPS_V2 is version 1 */
#define GSL_STRIPS_V2           0xF2
#define GSL_STRIP_MODE          0x03    /* the flags' mode: 0, 1 or 2 */
#define GSL_STRIP_GRADIENT      0x04    /* + its last line's 8.8 speed */
#define GSL_STRIP_WAVE          0x08    /* + amplitude (px), wavelength (lines)
                                           and the crests' 8.8 lines a frame */
#define GSL_STRIP_HALF          0x10    /* a gradient's or wave's value every 2
                                           lines, not every line */
#define GSL_STRIP_TAPER         0x20    /* with a wave: + its last line's
                                           amplitude, the other its first's;
                                           either may be 0 */

/* set the strips up from a strip table, with the window at x. It can sit in
   any bank: it is only read now. Touches the VDP for the line counter only;
   the line interrupt starts at the first GSL_stripsVBlank. A table whose
   scroll never changes below line 0 (the playfield alone) runs nothing, and
   the other calls do nothing. Returns GSL_STRIPS_OK, or what is wrong. A
   tapered wave takes it ~20,000 cycles a value: 0.13 s one of 24 */
unsigned char GSL_stripsInit (const void *table, unsigned int x);

/* the bytes a strip table takes (either version): to copy one */
unsigned int GSL_stripsTableSize (const void *table);

/* move the strips on to the window's x after the frame's GSL_scroll
   (and the drifting ones and the waves on by a frame). Once a frame,
   during active display: it shows from the next GSL_stripsVBlank, which
   is when GSL_VBlank puts that x on the screen. The window moves 8 px a
   frame at the most; more is taken as a jump, the whole way from the x
   before (both 0..65535), so the strips at an x are the same however the
   window got there. A jump takes ~400 to ~750 cycles a strip and up to
   ~9,000 a gradient: make it with the screen off or blanked. A tapered
   wave costs more the faster its crests travel (PARALLAX.md section 7) */
void GSL_stripsUpdate (unsigned int x);

/* every VBlank, straight after GSL_VBlank and with interrupts enabled:
   the top strip's scroll, and the line interrupt started on the frame.
   Strips or not: with nothing to run it puts crt0_strips' dispatch back
   on SMS_isr, whatever has used the shadow registers */
void GSL_stripsVBlank (void);

/* no line interrupt until the next GSL_stripsVBlank. Call it before
   writing to the VDP outside the VBlank (GSL_refreshVDP...): the line
   interrupt writes the VDP's registers, which sends those writes
   elsewhere. And after anything that uses the shadow registers (SMSlib's
   aPLib, MBMlib: run them with interrupts disabled), before interrupts
   come back on: it puts crt0_strips' dispatch back on SMS_isr */
void GSL_stripsPause (void);

/* crt0_strips's interrupt handler when no strip's line is due: SMSlib's
   SMS_isr, with the registers the interrupt found. Never call it */
void GSL_stripsIdle (void);

#endif /* GSXSTRIPS_H_ */
