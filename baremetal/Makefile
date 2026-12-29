PLATFORM ?= pc_x86_64

BUILD      := build
PLAT_DIR   := platform/$(PLATFORM)
PLAT_BUILD := $(BUILD)/$(PLATFORM)
CORE_DIR   := ../src

# Portable kernel + ClassicMac core flags (BSP platform.mk supplies PLAT_FLAGS)
BASE_CXXFLAGS := -std=c++17 -O2 -fno-builtin -fno-stack-protector \
                 -ffunction-sections -fdata-sections \
                 -fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit \
                 -Wall -Wextra -Wno-unused-parameter -Werror \
                 -DCLASSICMAC_BAREMETAL=1 -Iinclude -I$(CORE_DIR)

KERNEL_OBJS := $(PLAT_BUILD)/kruntime.o \
               $(PLAT_BUILD)/klibcxx.o \
               $(PLAT_BUILD)/sandbox.o \
               $(PLAT_BUILD)/kmain.o

CORE_OBJS := $(PLAT_BUILD)/core_memory.o \
             $(PLAT_BUILD)/core_m68k.o \
             $(PLAT_BUILD)/core_ppc.o \
             $(PLAT_BUILD)/core_quickdraw.o \
             $(PLAT_BUILD)/core_color_qd.o \
             $(PLAT_BUILD)/core_fonts.o

.DEFAULT_GOAL := all

include $(PLAT_DIR)/platform.mk

CXXFLAGS := $(BASE_CXXFLAGS) $(PLAT_FLAGS)

.PHONY: all clean

all: $(PLAT_BUILD)/classicmac-os.elf

$(PLAT_BUILD):
	mkdir -p $(PLAT_BUILD)

$(PLAT_BUILD)/kruntime.o: kernel/kruntime.cpp include/bm/kruntime.h include/bm/hal.h | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

$(PLAT_BUILD)/klibcxx.o: kernel/klibcxx.cpp include/bm/kruntime.h | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

$(PLAT_BUILD)/sandbox.o: kernel/sandbox.cpp include/bm/sandbox.h include/bm/hal.h | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

$(PLAT_BUILD)/kmain.o: kernel/kmain.cpp include/bm/sandbox.h include/bm/hal.h include/bm/kruntime.h | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

$(PLAT_BUILD)/core_fonts.o: $(CORE_DIR)/fonts.cpp | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -DMACWEB_REAL_MACOS=1 -c -o $@ $<

$(PLAT_BUILD)/core_%.o: $(CORE_DIR)/%.cpp | $(PLAT_BUILD)
	$(PLAT_CXX) $(CXXFLAGS) -c -o $@ $<

clean:
	rm -rf $(BUILD)
