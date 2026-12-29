PLAT_CXX     ?= powerpc-linux-gnu-g++
PLAT_AS      ?= powerpc-linux-gnu-gcc
PLAT_LD      ?= powerpc-linux-gnu-ld
PLAT_OBJCOPY ?= powerpc-linux-gnu-objcopy

# Zero PowerPC emulation: kernel executes native PPC code directly!
PLAT_NATIVE_PPC := 1
PLAT_FLAGS      := -mcpu=750 -DCLASSICMAC_NATIVE_PPC=1 --param=min-pagesize=0
PLAT_LINKER     := $(PLAT_DIR)/linker.ld
PLAT_LIBGCC     := $(shell $(PLAT_CXX) -print-libgcc-file-name)

PLAT_OBJS := $(PLAT_BUILD)/boot_ppc.o \
             $(PLAT_BUILD)/hal_ofw_ppc.o

$(PLAT_BUILD)/boot_ppc.o: $(PLAT_DIR)/boot_ppc.S | $(PLAT_BUILD)
	$(PLAT_AS) -mcpu=750 -c -o $@ $<

$(PLAT_BUILD)/hal_ofw_ppc.o: $(PLAT_DIR)/hal_ofw_ppc.cpp include/bm/hal.h include/bm/kruntime.h | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

$(PLAT_BUILD)/classicmac-os.elf: $(PLAT_LINKER) $(PLAT_OBJS) $(KERNEL_OBJS) $(CORE_OBJS)
	$(PLAT_LD) -nostdlib --gc-sections --no-warn-rwx-segments -T $(PLAT_LINKER) -o $@ $(PLAT_OBJS) $(KERNEL_OBJS) $(CORE_OBJS) $(PLAT_LIBGCC)

run-qemu-g4: $(PLAT_BUILD)/classicmac-os.elf
	qemu-system-ppc -M mac99 -cpu G4 -m 256M -g 1024x768x32 -kernel $< -serial stdio

run-qemu-g3: $(PLAT_BUILD)/classicmac-os.elf
	qemu-system-ppc -M mac99 -cpu G3 -m 256M -g 1024x768x32 -kernel $< -serial stdio
