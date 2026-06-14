CC=sdcc
IHX2SMS=ihx2sms
PYTHON=python
DEVKITSMS_BASE=../../
ASSETS2BANKS=$(PYTHON) $(DEVKITSMS_BASE)/assets2banks/src/assets2banks.py
SMSLIB_BASE=$(DEVKITSMS_BASE)/SMSlib
SMSLIB_INCDIR=$(SMSLIB_BASE)/src
PEEP_RULES=$(SMSLIB_BASE)/src/peep-rules.txt
CRT0=$(DEVKITSMS_BASE)/crt0/crt0_sms.rel
SMSLIB_LIB=$(SMSLIB_BASE)/SMSlib.lib          # Use distributed lib
#SMSLIB_LIB=$(SMSLIB_BASE)/src/SMSlib.lib      # Use locally compiled lib
PSGLIB_BASE=$(DEVKITSMS_BASE)/PSGlib
PSGLIB_INCDIR=$(PSGLIB_BASE)/src
PSGLIB_LIB=$(PSGLIB_BASE)/PSGlib.lib          # Use distributed lib
#PSGLIB_LIB=$(PSGLIB_BASE)/src/PSGlib.lib      # Use locally compiled lib
GSXLIB_BASE=$(DEVKITSMS_BASE)/GSXLib
GSXLIB_INCDIR=$(GSXLIB_BASE)/src
GSXLIB_DIR=$(GSXLIB_BASE)                     # Use distributed modules
#GSXLIB_DIR=$(GSXLIB_BASE)/src                 # Use locally compiled modules

CFLAGS=-mz80 -I$(SMSLIB_INCDIR) -I$(PSGLIB_INCDIR) -I$(GSXLIB_INCDIR) --peep-file $(PEEP_RULES)
# the assets go in ROM bank 2 (visible at 0x8000-0xBFFF, mapped there by crt0 at startup)
LDFLAGS=-mz80 --no-std-crt0 --data-loc 0xC000 -Wl-b_BANK2=0x28000

PROGNAME=gsxlib_demo

all: $(PROGNAME).sms

# convert the data assets with assets2banks (generates bank2.c and bank2.h)
bank2.c bank2.h: assets
	$(ASSETS2BANKS) assets

bank2.rel: bank2.c
	$(CC) -c -mz80 --constseg BANK2 bank2.c

main.rel: main.c resources.c generated_luts.c bank2.h
	$(CC) $(CFLAGS) -c main.c

$(PROGNAME).ihx: main.rel bank2.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main.rel $(GSXLIB_DIR)/GSXLib_MT4.rel $(SMSLIB_LIB) $(PSGLIB_LIB) bank2.rel

$(PROGNAME).sms: $(PROGNAME).ihx
	$(IHX2SMS) $< $@

clean:
	rm -f *.rel *.ihx *.asm *.sym *.lst *.noi *.lk *.map bank2.c bank2.h $(PROGNAME).sms

# When a linking error occurs, sdcc returns an error and make fails. However
# a .ihx output file still gets created. This leads to make thinking that the .ihx
# file is up to date the next time it runs... This forces linking to take place
# every time make is called.
.PHONY: $(PROGNAME).ihx
