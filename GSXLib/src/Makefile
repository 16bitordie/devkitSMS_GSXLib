CC=sdcc
AR=sdar
AS=sdasz80
CFLAGS=-mz80
SMSLIB_INCDIR=../../SMSlib/src

OUTPUTS=GSXLib_MT2.rel GSXLib_MT4.rel GSXLib_MT8.rel GSXLib_MT2_H.rel GSXLib_MT4_H.rel GSXLib_MT8_H.rel GSXStrips.lib GSXAnim.lib crt0_strips.rel

ALL: $(OUTPUTS)

GSXLib_MT2.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=2 -c -o $@ $<

GSXLib_MT4.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=4 -c -o $@ $<

GSXLib_MT8.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=8 -c -o $@ $<

# The sideways-only builds: the window stays at y 0, and a column is the
# screen's 24 rows (GSL_HORIZONTAL_ONLY in GSXLib.c).
GSXLib_MT2_H.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=2 -DGSL_HORIZONTAL_ONLY -c -o $@ $<

GSXLib_MT4_H.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=4 -DGSL_HORIZONTAL_ONLY -c -o $@ $<

GSXLib_MT8_H.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=8 -DGSL_HORIZONTAL_ONLY -c -o $@ $<

# The strips (raster parallax) runtime: a library, so that a game links it
# only when it calls it. It uses SMSlib for the line interrupt.
GSXStrips.rel: GSXStrips.c GSXStrips.h
	$(CC) $(CFLAGS) -I$(SMSLIB_INCDIR) -c -o $@ $<

GSXStrips.lib: GSXStrips.rel
	$(AR) r $@ $^

# The animation runtime (ANIMATION.md section 4): a library too. It needs
# nothing else of GSXLib, nor SMSlib.
GSXAnim.rel: GSXAnim.c GSXAnim.h
	$(CC) $(CFLAGS) -c -o $@ $<

GSXAnim.lib: GSXAnim.rel
	$(AR) r $@ $^

# The strips' crt0, which a game that runs strips links in place of
# crt0_sms.rel: devkitSMS's crt0_sms with the IRQ vector on the strips'
# dispatch through the shadow registers (PARALLAX.md section 7).
crt0_strips.rel: crt0_strips.s
	$(AS) -g -o $<

clean:
	rm -f $(OUTPUTS) GSXStrips.rel GSXAnim.rel *.lst *.sym *.asm
