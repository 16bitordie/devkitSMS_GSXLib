CC=sdcc
IHX2SMS=ihx2sms
DEVKITSMS_BASE=../../
SMSLIB_BASE=$(DEVKITSMS_BASE)/SMSlib
SMSLIB_INCDIR=$(SMSLIB_BASE)/src
PEEP_RULES=$(SMSLIB_BASE)/src/peep-rules.txt
CRT0=$(DEVKITSMS_BASE)/crt0/crt0_sms.rel
SMSLIB_LIB=$(SMSLIB_BASE)/SMSlib.lib          # Use distributed lib
#SMSLIB_LIB=$(SMSLIB_BASE)/src/SMSlib.lib      # Use locally compiled lib
GSXLIB_BASE=$(DEVKITSMS_BASE)/GSXLib
GSXLIB_INCDIR=$(GSXLIB_BASE)/src
GSXLIB_DIR=$(GSXLIB_BASE)                     # Use distributed modules
#GSXLIB_DIR=$(GSXLIB_BASE)/src                 # Use locally compiled modules

# assets and map are shared with the gsxlib_parallax example
PARALLAX_DIR=../gsxlib_parallax

CFLAGS=-mz80 -I$(SMSLIB_INCDIR) -I$(GSXLIB_INCDIR) -I$(PARALLAX_DIR) --peep-file $(PEEP_RULES)
LDFLAGS=-mz80 --no-std-crt0 --data-loc 0xC000

LINK=$(CC) -o $@ $(LDFLAGS) $(CRT0) $< assets.rel map_parallax.rel $(GSXLIB_DIR)/GSXLib_MT4.rel $(SMSLIB_LIB)

all: gsxlib_wobble.sms gsxlib_flow.sms gsxlib_elastic.sms gsxlib_layers.sms

main_wobble.rel: main.c
	$(CC) $(CFLAGS) -DLINE_MODE=0 -c -o $@ main.c

main_flow.rel: main.c
	$(CC) $(CFLAGS) -DLINE_MODE=1 -c -o $@ main.c

main_elastic.rel: main.c
	$(CC) $(CFLAGS) -DLINE_MODE=2 -c -o $@ main.c

main_layers.rel: main.c
	$(CC) $(CFLAGS) -DLINE_MODE=3 -c -o $@ main.c

assets.rel: $(PARALLAX_DIR)/assets.c
	$(CC) $(CFLAGS) -c $(PARALLAX_DIR)/assets.c -o assets.rel

map_parallax.rel: $(PARALLAX_DIR)/map_parallax.c
	$(CC) $(CFLAGS) -c $(PARALLAX_DIR)/map_parallax.c -o map_parallax.rel

gsxlib_wobble.ihx: main_wobble.rel assets.rel map_parallax.rel
	$(LINK)

gsxlib_flow.ihx: main_flow.rel assets.rel map_parallax.rel
	$(LINK)

gsxlib_elastic.ihx: main_elastic.rel assets.rel map_parallax.rel
	$(LINK)

gsxlib_layers.ihx: main_layers.rel assets.rel map_parallax.rel
	$(LINK)

%.sms: %.ihx
	$(IHX2SMS) $< $@

clean:
	rm -f *.rel *.ihx *.asm *.sym *.lst *.noi *.lk *.map *.sms

# When a linking error occurs, sdcc returns an error and make fails. However
# a .ihx output file still gets created. This leads to make thinking that the .ihx
# file is up to date the next time it runs... This forces linking to take place
# every time make is called.
.PHONY: gsxlib_wobble.ihx gsxlib_flow.ihx gsxlib_elastic.ihx gsxlib_layers.ihx
