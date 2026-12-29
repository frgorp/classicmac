PLAT_CXX     := g++
PLAT_AS      := gcc
PLAT_LD      := ld
PLAT_OBJCOPY := objcopy

PLAT_FLAGS := -mno-red-zone -fno-pic -fno-pie
PLAT_LINKER := $(PLAT_DIR)/linker.ld
PLAT_LINK_TARGET := $(PLAT_BUILD)/classicmac-os64.elf

PLAT_OBJS := $(PLAT_BUILD)/boot.o \
             $(PLAT_BUILD)/hal_pc_x86_64.o

$(PLAT_BUILD)/boot.o: $(PLAT_DIR)/boot.S | $(PLAT_BUILD)
	$(PLAT_AS) -c -o $@ $<

$(PLAT_BUILD)/hal_pc_x86_64.o: $(PLAT_DIR)/hal_pc_x86_64.cpp include/bm/hal.h include/bm/kruntime.h | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

$(PLAT_BUILD)/classicmac-os64.elf: $(PLAT_LINKER) $(PLAT_OBJS) $(KERNEL_OBJS) $(CORE_OBJS)
	$(PLAT_LD) -nostdlib --gc-sections -T $(PLAT_LINKER) -o $@ $(PLAT_OBJS) $(KERNEL_OBJS) $(CORE_OBJS)

# Wrap 64-bit ELF in a 32-bit ELF container so Multiboot1 loaders (including
# qemu-system-x86_64 -kernel, GRUB, etc.) enter _start cleanly in 32-bit mode.
$(PLAT_BUILD)/classicmac-os.elf: $(PLAT_BUILD)/classicmac-os64.elf
	$(PLAT_OBJCOPY) -O elf32-i386 $< $@
	cp $@ $(BUILD)/classicmac-os.elf

run-qemu: $(PLAT_BUILD)/classicmac-os.elf
	qemu-system-x86_64 -kernel $< -m 256M -vga std -serial stdio
