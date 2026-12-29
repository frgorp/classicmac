PLAT_CXX     ?= aarch64-linux-gnu-g++
PLAT_AS      ?= aarch64-linux-gnu-gcc
PLAT_LD      ?= aarch64-linux-gnu-ld
PLAT_OBJCOPY ?= aarch64-linux-gnu-objcopy

PLAT_FLAGS       := -mcpu=cortex-a53 -mstrict-align -fno-pic -fno-pie -DCLASSICMAC_RPI_AARCH64=1
PLAT_LINKER      := $(PLAT_DIR)/linker.ld
PLAT_LIBGCC      := $(shell $(PLAT_CXX) -print-libgcc-file-name)

PLAT_OBJS := $(PLAT_BUILD)/boot_arm64.o \
             $(PLAT_BUILD)/hal_rpi_aarch64.o

$(PLAT_BUILD)/boot_arm64.o: $(PLAT_DIR)/boot_arm64.S | $(PLAT_BUILD)
	$(PLAT_AS) -mcpu=cortex-a53 -c -o $@ $<

$(PLAT_BUILD)/hal_rpi_aarch64.o: $(PLAT_DIR)/hal_rpi_aarch64.cpp include/bm/hal.h include/bm/kruntime.h | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

$(PLAT_BUILD)/classicmac-os.elf: $(PLAT_LINKER) $(PLAT_OBJS) $(KERNEL_OBJS) $(CORE_OBJS)
	$(PLAT_LD) -nostdlib --gc-sections --no-warn-rwx-segments -T $(PLAT_LINKER) -o $@ $(PLAT_OBJS) $(KERNEL_OBJS) $(CORE_OBJS) $(PLAT_LIBGCC)
	$(PLAT_OBJCOPY) -O binary $@ $(PLAT_BUILD)/kernel8.img

run-qemu: $(PLAT_BUILD)/classicmac-os.elf
	qemu-system-aarch64 -M raspi3b -m 1G -kernel $(PLAT_BUILD)/kernel8.img -serial stdio
