CC=sdcc
IHX2SMS=ihx2sms
DEVKITSMS_BASE=../../
SMSLIB_BASE=$(DEVKITSMS_BASE)/SMSlib
SMSLIB_INCDIR=$(SMSLIB_BASE)/src
PEEP_RULES=$(SMSLIB_BASE)/src/peep-rules.txt
CRT0=$(DEVKITSMS_BASE)/crt0/crt0_sms.rel
# The locally compiled lib: the distributed one predates SDCC's sdcccall(1)
# default. Note: keep any comment on its own line - GNU make includes
# trailing whitespace before an inline comment in the value.
SMSLIB_LIB=$(SMSLIB_BASE)/src/SMSlib.lib
GSXLIB_BASE=$(DEVKITSMS_BASE)/GSXLib
GSXLIB_INCDIR=$(GSXLIB_BASE)/src
# the distributed modules, next to GSXLib's README
GSXLIB_DIR=$(GSXLIB_BASE)
# the tiles and the map: the gsxlib_scroll example's
SCROLL_DIR=../gsxlib_scroll

CFLAGS=-mz80 -I$(SMSLIB_INCDIR) -I$(GSXLIB_INCDIR) -I$(SCROLL_DIR) --peep-file $(PEEP_RULES)
LDFLAGS=-mz80 --no-std-crt0 --data-loc 0xC000

PROGNAME=gsxlib_sideways

# for each metatile size, the sideways-only module on the map one screen
# tall, and the full module on it padded (the reference check/check.py
# compares the first with)
all: $(PROGNAME)_mt2.sms $(PROGNAME)_mt4.sms $(PROGNAME)_mt8.sms \
     $(PROGNAME)_mt2_full.sms $(PROGNAME)_mt4_full.sms $(PROGNAME)_mt8_full.sms

main.rel: main.c
	$(CC) $(CFLAGS) -c main.c

main_full.rel: main.c
	$(CC) $(CFLAGS) -DFULL_ENGINE -c -o $@ main.c

assets.rel: $(SCROLL_DIR)/assets.c
	$(CC) $(CFLAGS) -c -o $@ $<

map_mt%.rel: $(SCROLL_DIR)/map_mt%.c
	$(CC) $(CFLAGS) -c -o $@ $<

$(PROGNAME)_mt2.ihx: main.rel assets.rel map_mt2.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main.rel assets.rel map_mt2.rel $(GSXLIB_DIR)/GSXLib_MT2_H.rel $(SMSLIB_LIB)

$(PROGNAME)_mt2_full.ihx: main_full.rel assets.rel map_mt2.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main_full.rel assets.rel map_mt2.rel $(GSXLIB_DIR)/GSXLib_MT2.rel $(SMSLIB_LIB)

$(PROGNAME)_mt4.ihx: main.rel assets.rel map_mt4.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main.rel assets.rel map_mt4.rel $(GSXLIB_DIR)/GSXLib_MT4_H.rel $(SMSLIB_LIB)

$(PROGNAME)_mt4_full.ihx: main_full.rel assets.rel map_mt4.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main_full.rel assets.rel map_mt4.rel $(GSXLIB_DIR)/GSXLib_MT4.rel $(SMSLIB_LIB)

$(PROGNAME)_mt8.ihx: main.rel assets.rel map_mt8.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main.rel assets.rel map_mt8.rel $(GSXLIB_DIR)/GSXLib_MT8_H.rel $(SMSLIB_LIB)

$(PROGNAME)_mt8_full.ihx: main_full.rel assets.rel map_mt8.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main_full.rel assets.rel map_mt8.rel $(GSXLIB_DIR)/GSXLib_MT8.rel $(SMSLIB_LIB)

%.sms: %.ihx
	$(IHX2SMS) $< $@

clean:
	rm -f *.rel *.ihx *.asm *.sym *.lst *.noi *.lk *.map *.sms

# When a linking error occurs, sdcc returns an error and make fails. However
# a .ihx output file still gets created. This leads to make thinking that the .ihx
# file is up to date the next time it runs... This forces linking to take place
# every time make is called.
.PHONY: $(PROGNAME)_mt2.ihx $(PROGNAME)_mt2_full.ihx $(PROGNAME)_mt4.ihx $(PROGNAME)_mt4_full.ihx $(PROGNAME)_mt8.ihx $(PROGNAME)_mt8_full.ihx
