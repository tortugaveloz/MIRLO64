# padprof_rom: a game that logs what it reads of the four controllers (padprof_rom.c), for sim/mips_soc/padprof_check.py.
#
#   make -f padprof_rom.mk [MIRLO=<checkout>] [BUILD=<dir>] [MIPS_CC=... MIPS_BIN=...]       -> $(BUILD)/padprof_rom.z64
MIRLO  ?= ../../..
BUILD  ?= build_padprof
include $(MIRLO)/lang/mips/mips.mk
GCFLAGS = $(MIPS_GAME_CFLAGS) -O2 -fno-strict-aliasing -ffreestanding $(EXTRA)
all: $(BUILD)/padprof_rom.z64
$(BUILD)/padprof_rom.o: padprof_rom.c
	@mkdir -p $(BUILD)
	$(MIPS_GCC) $(GCFLAGS) -c $< -o $@
$(BUILD)/padprof_rom.elf: $(BUILD)/padprof_rom.o layout_game.ld
	$(MIPS_LD) -EB -T layout_game.ld --gc-sections -o $@ $<
$(BUILD)/padprof_rom.bin: $(BUILD)/padprof_rom.elf
	$(MIPS_OBJCOPY) -O binary $< $@
$(BUILD)/padprof_rom.z64: $(BUILD)/padprof_rom.bin
	python3 -c "import struct,sys; g=open(sys.argv[1],'rb').read(); h=struct.pack('>IIII',0x80371240,0x0F,0x80000400,0x1444)+bytes(16)+b'PADPROF TEST'.ljust(20); open(sys.argv[2],'wb').write((h.ljust(0x1000,b'\0')+g).ljust(0x101000,b'\0'))" $< $@
clean:
	rm -rf $(BUILD)
.PHONY: all clean
