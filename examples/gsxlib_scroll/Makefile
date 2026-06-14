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

CFLAGS=-mz80 -I$(SMSLIB_INCDIR) -I$(GSXLIB_INCDIR) --peep-file $(PEEP_RULES)
LDFLAGS=-mz80 --no-std-crt0 --data-loc 0xC000

PROGNAME=gsxlib_scroll

# one ROM per GSXLib metatile size variant - same main.c, different
# engine module and map data
all: $(PROGNAME)_mt2.sms $(PROGNAME)_mt4.sms $(PROGNAME)_mt8.sms

%.rel: %.c
	$(CC) $(CFLAGS) -c $<

main.rel: main.c assets.h
	$(CC) $(CFLAGS) -c main.c

$(PROGNAME)_mt2.ihx: main.rel assets.rel map_mt2.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main.rel assets.rel map_mt2.rel $(GSXLIB_DIR)/GSXLib_MT2.rel $(SMSLIB_LIB)

$(PROGNAME)_mt4.ihx: main.rel assets.rel map_mt4.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main.rel assets.rel map_mt4.rel $(GSXLIB_DIR)/GSXLib_MT4.rel $(SMSLIB_LIB)

$(PROGNAME)_mt8.ihx: main.rel assets.rel map_mt8.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main.rel assets.rel map_mt8.rel $(GSXLIB_DIR)/GSXLib_MT8.rel $(SMSLIB_LIB)

%.sms: %.ihx
	$(IHX2SMS) $< $@

clean:
	rm -f *.rel *.ihx *.asm *.sym *.lst *.noi *.lk *.map $(PROGNAME)_mt2.sms $(PROGNAME)_mt4.sms $(PROGNAME)_mt8.sms

# When a linking error occurs, sdcc returns an error and make fails. However
# a .ihx output file still gets created. This leads to make thinking that the .ihx
# file is up to date the next time it runs... This forces linking to take place
# every time make is called.
.PHONY: $(PROGNAME)_mt2.ihx $(PROGNAME)_mt4.ihx $(PROGNAME)_mt8.ihx
