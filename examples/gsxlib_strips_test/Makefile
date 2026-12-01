CC=sdcc
IHX2SMS=ihx2sms
DEVKITSMS_BASE=../../
SMSLIB_BASE=$(DEVKITSMS_BASE)/SMSlib
SMSLIB_INCDIR=$(SMSLIB_BASE)/src
PEEP_RULES=$(SMSLIB_BASE)/src/peep-rules.txt
# The locally compiled lib: the distributed one predates SDCC's sdcccall(1)
# default. Note: keep any comment on its own line - GNU make includes
# trailing whitespace before an inline comment in the value.
SMSLIB_LIB=$(SMSLIB_BASE)/src/SMSlib.lib
GSXLIB_BASE=$(DEVKITSMS_BASE)/GSXLib
GSXLIB_INCDIR=$(GSXLIB_BASE)/src
# The strips runtime and its crt0, from GSXLib/src's Makefile
GSXSTRIPS_LIB=$(GSXLIB_INCDIR)/GSXStrips.lib
CRT0=$(GSXLIB_INCDIR)/crt0_strips.rel

CFLAGS=-mz80 -I$(SMSLIB_INCDIR) -I$(GSXLIB_INCDIR) --peep-file $(PEEP_RULES)
LDFLAGS=-mz80 --no-std-crt0 --data-loc 0xC000

PROGNAME=gsxlib_strips_test

all: $(PROGNAME).sms

main.rel: main.c
	$(CC) $(CFLAGS) -c main.c

$(PROGNAME).ihx: main.rel $(GSXSTRIPS_LIB) $(CRT0)
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main.rel $(GSXSTRIPS_LIB) $(SMSLIB_LIB)

$(PROGNAME).sms: $(PROGNAME).ihx
	$(IHX2SMS) $< $@

clean:
	rm -f *.rel *.ihx *.asm *.sym *.lst *.noi *.lk *.map $(PROGNAME).sms

.PHONY: $(PROGNAME).ihx
