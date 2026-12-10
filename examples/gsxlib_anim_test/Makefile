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
CRT0=$(DEVKITSMS_BASE)/crt0/crt0_sms.rel
GSXLIB_INCDIR=$(DEVKITSMS_BASE)/GSXLib/src
# The animation runtime, from GSXLib/src's Makefile
GSXANIM_LIB=$(GSXLIB_INCDIR)/GSXAnim.lib

CFLAGS=-mz80 -I$(SMSLIB_INCDIR) -I$(GSXLIB_INCDIR) --peep-file $(PEEP_RULES)
LDFLAGS=-mz80 --no-std-crt0 --data-loc 0xC000

PROGNAME=gsxlib_anim_test

all: $(PROGNAME).sms

main.rel: main.c tables.h
	$(CC) $(CFLAGS) -c main.c

# tables.c and tables.h: python check/make_tables.py
tables.rel: tables.c tables.h
	$(CC) $(CFLAGS) -c tables.c

$(PROGNAME).ihx: main.rel tables.rel $(GSXANIM_LIB)
	$(CC) -o $@ $(LDFLAGS) $(CRT0) main.rel tables.rel $(GSXANIM_LIB) $(SMSLIB_LIB)

$(PROGNAME).sms: $(PROGNAME).ihx
	$(IHX2SMS) $< $@

clean:
	rm -f *.rel *.ihx *.asm *.sym *.lst *.noi *.lk *.map $(PROGNAME).sms

.PHONY: $(PROGNAME).ihx
