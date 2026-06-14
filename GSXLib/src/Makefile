CC=sdcc
CFLAGS=-mz80

OUTPUTS=GSXLib_MT2.rel GSXLib_MT4.rel GSXLib_MT8.rel

ALL: $(OUTPUTS)

GSXLib_MT2.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=2 -c -o $@ $<

GSXLib_MT4.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=4 -c -o $@ $<

GSXLib_MT8.rel: GSXLib.c GSXLib.h
	$(CC) $(CFLAGS) -DGSL_METATILE_SIZE=8 -c -o $@ $<

clean:
	rm -f $(OUTPUTS) *.lst *.sym *.asm
