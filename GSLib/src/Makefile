CC=sdcc
CFLAGS=-mz80

OUTPUT=GSLib.rel

all: $(OUTPUT)

GSLib.rel: GSLib.c GSLib.h
	$(CC) $(CFLAGS) -c -o $@ $<

clean:
	rm -f $(OUTPUT) *.lst *.sym *.asm
