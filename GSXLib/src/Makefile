CC=sdcc
AR=sdar
AS=sdasz80
CFLAGS=-mz80
SMSLIB_INCDIR=../../SMSlib/src

OUTPUTS=GSXLib_MT2.rel GSXLib_MT4.rel GSXLib_MT8.rel GSXStrips.lib crt0_strips.rel

ALL: $(OUTPUTS)

GSXLib_MT2.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=2 -c -o $@ $<

GSXLib_MT4.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=4 -c -o $@ $<

GSXLib_MT8.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=8 -c -o $@ $<

# The strips (raster parallax) runtime: a library, so that a game links it
# only when it calls it. It uses SMSlib for the line interrupt.
GSXStrips.rel: GSXStrips.c GSXStrips.h
	$(CC) $(CFLAGS) -I$(SMSLIB_INCDIR) -c -o $@ $<

GSXStrips.lib: GSXStrips.rel
	$(AR) r $@ $^

# Optional: devkitSMS's crt0_sms with the IRQ vector on GSL_stripsISR, for a
# game that runs strips and wants their line interrupts cheaper.
crt0_strips.rel: crt0_strips.s
	$(AS) -g -o $<

clean:
	rm -f $(OUTPUTS) GSXStrips.rel *.lst *.sym *.asm
