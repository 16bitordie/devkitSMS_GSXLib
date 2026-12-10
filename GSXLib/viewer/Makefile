CC=sdcc
IHX2SMS=ihx2sms
DEVKITSMS_BASE=../../
SMSLIB_BASE=$(DEVKITSMS_BASE)/SMSlib
SMSLIB_INCDIR=$(SMSLIB_BASE)/src
PEEP_RULES=$(SMSLIB_BASE)/src/peep-rules.txt
# Use the locally compiled SMSlib: the distributed lib predates the SDCC 4.2+ calling
# convention and no longer links (conflicting sdcccall options). GSXLib modules are fine
# either way. (Keep comments on their own line: trailing comments leave the padding
# spaces inside the value.)
SMSLIB_LIB=$(SMSLIB_BASE)/src/SMSlib.lib
#SMSLIB_LIB=$(SMSLIB_BASE)/SMSlib.lib
GSXLIB_INCDIR=../src
GSXLIB_DIR=..
#GSXLIB_DIR=../src
# The strips runtime (data version 3's strip table), from GSXLib/src's Makefile,
# and its crt0: devkitSMS's crt0_sms with the IRQ vector on the strips' dispatch
# through the shadow registers (GSL_stripsInit refuses to run without it).
GSXSTRIPS_LIB=$(GSXLIB_DIR)/GSXStrips.lib
# The animation runtime (data version 4's animation table), from GSXLib/src's Makefile
GSXANIM_LIB=$(GSXLIB_DIR)/GSXAnim.lib
CRT0=$(GSXLIB_DIR)/crt0_strips.rel

CFLAGS=-mz80 -I$(SMSLIB_INCDIR) -I$(GSXLIB_INCDIR) --peep-file $(PEEP_RULES)
# bank 2 = metatile definitions, bank 3 = descriptor/palette/tiles/scrolltable
LDFLAGS=-mz80 --no-std-crt0 --data-loc 0xC000 -Wl-b_BANK2=0x28000 -Wl-b_BANK3=0x38000

all: gsxlib_viewer_mt2.sms gsxlib_viewer_mt4.sms gsxlib_viewer_mt8.sms gsxlib_viewer_raw.sms

main_mt%.rel: main.c
	$(CC) $(CFLAGS) -DVIEWER_MT=$* -c -o $@ main.c

main_raw.rel: main_raw.c
	$(CC) $(CFLAGS) -c -o $@ main_raw.c

bank2.rel: bank2.c
	$(CC) -c -mz80 --constseg BANK2 bank2.c

bank3.rel: bank3.c
	$(CC) -c -mz80 --constseg BANK3 bank3.c

gsxlib_viewer_mt2.ihx: main_mt2.rel bank2.rel bank3.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main_mt2.rel $(GSXLIB_DIR)/GSXLib_MT2.rel $(GSXSTRIPS_LIB) $(GSXANIM_LIB) $(SMSLIB_LIB) bank2.rel bank3.rel

gsxlib_viewer_mt4.ihx: main_mt4.rel bank2.rel bank3.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main_mt4.rel $(GSXLIB_DIR)/GSXLib_MT4.rel $(GSXSTRIPS_LIB) $(GSXANIM_LIB) $(SMSLIB_LIB) bank2.rel bank3.rel

gsxlib_viewer_mt8.ihx: main_mt8.rel bank2.rel bank3.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main_mt8.rel $(GSXLIB_DIR)/GSXLib_MT8.rel $(GSXSTRIPS_LIB) $(GSXANIM_LIB) $(SMSLIB_LIB) bank2.rel bank3.rel

gsxlib_viewer_raw.ihx: main_raw.rel bank2.rel bank3.rel
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main_raw.rel $(GSXSTRIPS_LIB) $(GSXANIM_LIB) $(SMSLIB_LIB) bank2.rel bank3.rel

%.sms: %.ihx
	$(IHX2SMS) $< $@

clean:
	rm -f *.rel *.ihx *.asm *.sym *.lst *.noi *.lk *.map *.sms

.PHONY: gsxlib_viewer_mt2.ihx gsxlib_viewer_mt4.ihx gsxlib_viewer_mt8.ihx gsxlib_viewer_raw.ihx
