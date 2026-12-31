CC=sdcc
AS=sdasz80
IHX2SMS=ihx2sms
DEVKITSMS_BASE=../../
SMSLIB_BASE=$(DEVKITSMS_BASE)/SMSlib
SMSLIB_INCDIR=$(SMSLIB_BASE)/src
PEEP_RULES=$(SMSLIB_BASE)/src/peep-rules.txt
# The locally compiled lib: the distributed one predates SDCC's sdcccall(1)
# default, and its calls would take their arguments elsewhere. Note: keep any
# comment on its own line - GNU make includes trailing whitespace before an
# inline comment in the value.
SMSLIB_LIB=$(SMSLIB_BASE)/src/SMSlib.lib

# this example uses its OWN crt0 (the IRQ vector at 0x38 dispatches through
# the shadow registers to the handlers in isr_colors.s), not crt0_sms.rel
CRT0=crt0_colors.rel

CFLAGS=-mz80 -I$(SMSLIB_INCDIR) --peep-file $(PEEP_RULES)
LDFLAGS=-mz80 --no-std-crt0 --data-loc 0xC000

PROGNAME=gsxlib_line_colors

OBJS=main.rel isr_colors.rel

all: $(PROGNAME).sms

crt0_colors.rel: crt0_colors.s
	$(AS) -g -o crt0_colors.rel crt0_colors.s

isr_colors.rel: isr_colors.s
	$(AS) -g -o isr_colors.rel isr_colors.s

main.rel: main.c tests.h
	$(CC) $(CFLAGS) -c main.c

$(PROGNAME).ihx: $(CRT0) $(OBJS)
	$(CC) -o $@ $(LDFLAGS) $(CRT0) $(OBJS) $(SMSLIB_LIB)

$(PROGNAME).sms: $(PROGNAME).ihx
	$(IHX2SMS) $< $@

clean:
	rm -f *.rel *.ihx *.asm *.sym *.lst *.noi *.lk *.map $(PROGNAME).sms

.PHONY: $(PROGNAME).ihx
