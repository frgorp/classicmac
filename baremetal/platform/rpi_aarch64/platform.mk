PLAT_CXX     := aarch64-linux-gnu-g++
PLAT_AS      := aarch64-linux-gnu-gcc
PLAT_LD      := aarch64-linux-gnu-ld
PLAT_OBJCOPY := aarch64-linux-gnu-objcopy

PLAT_FLAGS := -mgeneral-regs-only
PLAT_OBJS  := $(PLAT_BUILD)/hal_rpi_aarch64.o

$(PLAT_BUILD)/hal_rpi_aarch64.o: $(PLAT_DIR)/hal_rpi_aarch64.cpp include/bm/hal.h | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

$(PLAT_BUILD)/classicmac-os.elf:
	@echo "rpi_aarch64 is a documented porting skeleton (see platform/rpi_aarch64/README.md)."
	@exit 1
