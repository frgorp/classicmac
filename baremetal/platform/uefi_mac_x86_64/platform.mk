PLAT_CXX     ?= x86_64-w64-mingw32-g++
PLAT_AS      ?= x86_64-w64-mingw32-as
PLAT_LD      ?= x86_64-w64-mingw32-ld
PLAT_OBJCOPY ?= x86_64-w64-mingw32-objcopy

# Native PE32+ x86_64 UEFI application (BOOTX64.EFI, subsystem 10)
PLAT_FLAGS       := -mno-red-zone -fno-asynchronous-unwind-tables -fshort-wchar -DCLASSICMAC_UEFI=1
PLAT_LINK_TARGET := $(PLAT_BUILD)/BOOTX64.EFI
PLAT_LIBGCC      := $(shell $(PLAT_CXX) -print-libgcc-file-name)

PLAT_OBJS := $(PLAT_BUILD)/boot_uefi.o \
             $(PLAT_BUILD)/hal_uefi_mac.o

$(PLAT_BUILD)/boot_uefi.o: $(PLAT_DIR)/boot_uefi.S | $(PLAT_BUILD)
	$(PLAT_AS) -o $@ $<

$(PLAT_BUILD)/hal_uefi_mac.o: $(PLAT_DIR)/hal_uefi_mac.cpp include/bm/hal.h include/bm/kruntime.h | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

$(PLAT_BUILD)/BOOTX64.EFI: $(PLAT_OBJS) $(KERNEL_OBJS) $(CORE_OBJS)
	$(PLAT_LD) -nostdlib --subsystem 10 -e efi_main --gc-sections -o $@ $(PLAT_OBJS) $(KERNEL_OBJS) $(CORE_OBJS) $(PLAT_LIBGCC)
	mkdir -p $(PLAT_BUILD)/esp/EFI/BOOT
	cp $@ $(PLAT_BUILD)/esp/EFI/BOOT/BOOTX64.EFI

$(PLAT_BUILD)/classicmac-os.elf: $(PLAT_BUILD)/BOOTX64.EFI
	cp $< $@

OVMF_FD ?= $(firstword $(wildcard $(HOME)/.local/qemu/usr/share/ovmf/OVMF.fd /usr/share/ovmf/OVMF.fd /usr/share/OVMF/OVMF_CODE.fd))

run-qemu: $(PLAT_BUILD)/BOOTX64.EFI
	qemu-system-x86_64 -bios $(OVMF_FD) \
		-drive format=raw,file=fat:rw:$(PLAT_BUILD)/esp -m 256M -vga std -serial stdio
