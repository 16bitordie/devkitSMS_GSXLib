CC=sdcc
AS=sdasz80
IHX2SMS=ihx2sms
DEVKITSMS_BASE=../../
SMSLIB_BASE=$(DEVKITSMS_BASE)/SMSlib
SMSLIB_INCDIR=$(SMSLIB_BASE)/src
PEEP_RULES=$(SMSLIB_BASE)/src/peep-rules.txt
# Use the distributed lib (switch to $(SMSLIB_BASE)/src/SMSlib.lib for a
# locally compiled one). Note: keep any comment on its own line - GNU make
# includes trailing whitespace before an inline comment in the value.
SMSLIB_LIB=$(SMSLIB_BASE)/SMSlib.lib
GSXLIB_BASE=$(DEVKITSMS_BASE)/GSXLib
GSXLIB_INCDIR=$(GSXLIB_BASE)/src
# Use the distributed modules (switch to $(GSXLIB_BASE)/src for local builds)
GSXLIB_DIR=$(GSXLIB_BASE)

# the custom crt0 (IRQ vector at 0x38 -> our raster ISR) is shared with the
# gsxlib_layers_1px example; assets and map with the gsxlib_parallax one
LAYERS1PX_DIR=../gsxlib_layers_1px
PARALLAX_DIR=../gsxlib_parallax
CRT0=crt0_raster.rel

CFLAGS=-mz80 -I$(SMSLIB_INCDIR) -I$(GSXLIB_INCDIR) -I$(PARALLAX_DIR) --peep-file $(PEEP_RULES)
LDFLAGS=-mz80 --no-std-crt0 --data-loc 0xC000

PROGNAME=gsxlib_lake_foreground_1px

OBJS=main.rel assets.rel map_parallax.rel

all: $(PROGNAME).sms

crt0_raster.rel: $(LAYERS1PX_DIR)/crt0_raster.s
	$(AS) -g -o crt0_raster.rel $(LAYERS1PX_DIR)/crt0_raster.s

main.rel: main.c
	$(CC) $(CFLAGS) -c main.c

assets.rel: $(PARALLAX_DIR)/assets.c
	$(CC) $(CFLAGS) -c $(PARALLAX_DIR)/assets.c -o assets.rel

map_parallax.rel: $(PARALLAX_DIR)/map_parallax.c
	$(CC) $(CFLAGS) -c $(PARALLAX_DIR)/map_parallax.c -o map_parallax.rel

$(PROGNAME).ihx: $(CRT0) $(OBJS)
	$(CC) -o $@ $(LDFLAGS) $(CRT0) $(OBJS) $(GSXLIB_DIR)/GSXLib_MT4.rel $(SMSLIB_LIB)

$(PROGNAME).sms: $(PROGNAME).ihx
	$(IHX2SMS) $< $@

clean:
	rm -f *.rel *.ihx *.asm *.sym *.lst *.noi *.lk *.map $(PROGNAME).sms

.PHONY: $(PROGNAME).ihx
