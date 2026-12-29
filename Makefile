export PATH := $(HOME)/.local/bin:$(HOME)/.local/cross/bin:$(PATH)

CMAKE              ?= cmake
CTEST              ?= ctest
BUILD_LINUX        ?= build-linux
BUILD_WIN64        ?= build-win64
BUILD_MACWEB_LINUX ?= build-macweb-linux
BUILD_MACWEB_PROXY ?= build-macweb-proxy
BUILD_MACWEB_WIN64 ?= build-macweb-win64
BUILD_MACWEB_PPC   ?= build-macweb-ppc
BUILD_MACWEB_M68K  ?= build-macweb-m68k-linux
BUILD_MACWEB_PPCL  ?= build-macweb-ppc-linux
BUILD_MACPAINT_LINUX   ?= build-macpaint-linux
BUILD_MACPAINT_WIN64   ?= build-macpaint-win64
BUILD_SIMPLETEXT_LINUX ?= build-simpletext-linux
BUILD_SIMPLETEXT_WIN64 ?= build-simpletext-win64
BUILD_CALC_LINUX       ?= build-calculator-linux
BUILD_CALC_WIN64       ?= build-calculator-win64
BUILD_MOVIE_LINUX      ?= build-movieplayer-linux
BUILD_MOVIE_WIN64      ?= build-movieplayer-win64
BUILD_SCRIPT_LINUX     ?= build-script-editor-linux
BUILD_SCRIPT_WIN64     ?= build-script-editor-win64
BUILD_DFA_LINUX        ?= build-disk-first-aid-linux
BUILD_DFA_WIN64        ?= build-disk-first-aid-win64
BUILD_PROF_LINUX       ?= build-system-profiler-linux
BUILD_PROF_WIN64       ?= build-system-profiler-win64
BUILD_IR40_LINUX       ?= build-iron-crusade-linux
BUILD_IR40_WIN64       ?= build-iron-crusade-win64
MACWEB_PROXY_URL   ?= http://127.0.0.1:8080
MACWEB_MODE        ?= STANDALONE
MACWEB_WIDGETS     ?= TOOLBOX_EMU
BAREMETAL_PLATFORM ?= pc_x86_64
JOBS               ?= $(shell nproc 2>/dev/null || echo 4)

.PHONY: all linux win64 macweb-linux macweb-proxy macweb-win64 macweb-ppc \
        macweb-m68k-linux macweb-ppc-linux macpaint-linux macpaint-win64 \
        simpletext-linux simpletext-win64 calculator-linux calculator-win64 \
        movieplayer-linux movieplayer-win64 script-editor-linux script-editor-win64 \
        disk-first-aid-linux disk-first-aid-win64 system-profiler-linux system-profiler-win64 \
        iron-crusade-linux iron-crusade-win64 \
        baremetal baremetal-qemu baremetal-ppc baremetal-ppc-qemu \
        baremetal-uefi baremetal-uefi-qemu baremetal-rpi baremetal-rpi-qemu \
        mac-packages apps test check-all clean

all: linux win64

linux:
	$(CMAKE) -S . -B $(BUILD_LINUX) -DCMAKE_BUILD_TYPE=Release \
		-DMACWEB_NETWORK_MODE=$(MACWEB_MODE) -DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	$(CMAKE) --build $(BUILD_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_LINUX)/classicmac

win64:
	$(CMAKE) -S . -B $(BUILD_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-mingw64.cmake \
		-DMACWEB_NETWORK_MODE=$(MACWEB_MODE) -DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	$(CMAKE) --build $(BUILD_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_WIN64)/classicmac.exe

# Standalone MacWeb browser (Mode 3: Standalone Direct TLS by default)
macweb-linux:
	$(CMAKE) -S browser -B $(BUILD_MACWEB_LINUX) -DCMAKE_BUILD_TYPE=Release \
		-DMACWEB_NETWORK_MODE=STANDALONE -DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	$(CMAKE) --build $(BUILD_MACWEB_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_MACWEB_LINUX)/macweb
	@$(BUILD_MACWEB_LINUX)/macweb --version

# Standalone MacWeb browser configured for Mode 1 (Companion Proxy)
macweb-proxy:
	$(CMAKE) -S browser -B $(BUILD_MACWEB_PROXY) -DCMAKE_BUILD_TYPE=Release \
		-DMACWEB_NETWORK_MODE=PROXY -DMACWEB_PROXY_URL="$(MACWEB_PROXY_URL)" \
		-DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	$(CMAKE) --build $(BUILD_MACWEB_PROXY) -j$(JOBS)
	@ls -lh $(BUILD_MACWEB_PROXY)/macweb
	@$(BUILD_MACWEB_PROXY)/macweb --version

# Standalone MacWeb Windows x64 static cross-compile
macweb-win64:
	$(CMAKE) -S browser -B $(BUILD_MACWEB_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake \
		-DMACWEB_NETWORK_MODE=$(MACWEB_MODE) -DMACWEB_PROXY_URL="$(MACWEB_PROXY_URL)" \
		-DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	$(CMAKE) --build $(BUILD_MACWEB_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_MACWEB_WIN64)/macweb.exe

# Standalone MacWeb PowerPC Classic Mac OS 7.5.5 - 9.2.2 (requires Retro68 PPC toolchain)
macweb-ppc:
	$(CMAKE) -S browser -B $(BUILD_MACWEB_PPC) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-ppc-retro68.cmake \
		-DMACWEB_NETWORK_MODE=$(MACWEB_MODE) -DMACWEB_PROXY_URL="$(MACWEB_PROXY_URL)"
	$(CMAKE) --build $(BUILD_MACWEB_PPC) -j$(JOBS)

# Standalone MacWeb Motorola m68k (68020 big-endian Linux cross-compile)
macweb-m68k-linux:
	$(CMAKE) -S browser -B $(BUILD_MACWEB_M68K) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-m68k-linux.cmake \
		-DMACWEB_NETWORK_MODE=PROXY -DMACWEB_PROXY_URL="$(MACWEB_PROXY_URL)"
	$(CMAKE) --build $(BUILD_MACWEB_M68K) -j$(JOBS)
	@file $(BUILD_MACWEB_M68K)/macweb

# Standalone MacWeb PowerPC 32-bit big-endian Linux cross-compile
macweb-ppc-linux:
	$(CMAKE) -S browser -B $(BUILD_MACWEB_PPCL) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-ppc-linux.cmake \
		-DMACWEB_NETWORK_MODE=PROXY -DMACWEB_PROXY_URL="$(MACWEB_PROXY_URL)"
	$(CMAKE) --build $(BUILD_MACWEB_PPCL) -j$(JOBS)
	@file $(BUILD_MACWEB_PPCL)/macweb

# Standalone Clean-Room ClassicMac Apps (split out of OS core into apps/; distinct names from real Apple apps)
macpaint-linux:
	$(CMAKE) -S apps/macpaint -B $(BUILD_MACPAINT_LINUX) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(BUILD_MACPAINT_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_MACPAINT_LINUX)/classicpaint

macpaint-win64:
	$(CMAKE) -S apps/macpaint -B $(BUILD_MACPAINT_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake
	$(CMAKE) --build $(BUILD_MACPAINT_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_MACPAINT_WIN64)/classicpaint.exe

simpletext-linux:
	$(CMAKE) -S apps/simpletext -B $(BUILD_SIMPLETEXT_LINUX) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(BUILD_SIMPLETEXT_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_SIMPLETEXT_LINUX)/classictext

simpletext-win64:
	$(CMAKE) -S apps/simpletext -B $(BUILD_SIMPLETEXT_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake
	$(CMAKE) --build $(BUILD_SIMPLETEXT_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_SIMPLETEXT_WIN64)/classictext.exe

calculator-linux:
	$(CMAKE) -S apps/calculator -B $(BUILD_CALC_LINUX) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(BUILD_CALC_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_CALC_LINUX)/classiccalc

calculator-win64:
	$(CMAKE) -S apps/calculator -B $(BUILD_CALC_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake
	$(CMAKE) --build $(BUILD_CALC_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_CALC_WIN64)/classiccalc.exe

movieplayer-linux:
	$(CMAKE) -S apps/movieplayer -B $(BUILD_MOVIE_LINUX) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(BUILD_MOVIE_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_MOVIE_LINUX)/classicplayer

movieplayer-win64:
	$(CMAKE) -S apps/movieplayer -B $(BUILD_MOVIE_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake
	$(CMAKE) --build $(BUILD_MOVIE_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_MOVIE_WIN64)/classicplayer.exe

script-editor-linux:
	$(CMAKE) -S apps/script_editor -B $(BUILD_SCRIPT_LINUX) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(BUILD_SCRIPT_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_SCRIPT_LINUX)/classicscript

script-editor-win64:
	$(CMAKE) -S apps/script_editor -B $(BUILD_SCRIPT_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake
	$(CMAKE) --build $(BUILD_SCRIPT_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_SCRIPT_WIN64)/classicscript.exe

disk-first-aid-linux:
	$(CMAKE) -S apps/disk_first_aid -B $(BUILD_DFA_LINUX) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(BUILD_DFA_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_DFA_LINUX)/classicdiskcheck

disk-first-aid-win64:
	$(CMAKE) -S apps/disk_first_aid -B $(BUILD_DFA_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake
	$(CMAKE) --build $(BUILD_DFA_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_DFA_WIN64)/classicdiskcheck.exe

system-profiler-linux:
	$(CMAKE) -S apps/system_profiler -B $(BUILD_PROF_LINUX) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(BUILD_PROF_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_PROF_LINUX)/classicprofiler

system-profiler-win64:
	$(CMAKE) -S apps/system_profiler -B $(BUILD_PROF_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake
	$(CMAKE) --build $(BUILD_PROF_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_PROF_WIN64)/classicprofiler.exe

iron-crusade-linux:
	$(CMAKE) -S apps/iron_crusade -B $(BUILD_IR40_LINUX) -DCMAKE_BUILD_TYPE=Release
	$(CMAKE) --build $(BUILD_IR40_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_IR40_LINUX)/ironcrusade

iron-crusade-win64:
	$(CMAKE) -S apps/iron_crusade -B $(BUILD_IR40_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake
	$(CMAKE) --build $(BUILD_IR40_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_IR40_WIN64)/ironcrusade.exe

# Portable bare-metal ClassicMac OS (Platform-Agnostic Kernel + HAL + BSPs)
baremetal:
	$(MAKE) -C baremetal PLATFORM=$(BAREMETAL_PLATFORM) all
	@ls -lh baremetal/build/$(BAREMETAL_PLATFORM)/classicmac-os.elf

baremetal-qemu: baremetal
	$(MAKE) -C baremetal PLATFORM=pc_x86_64 run-qemu

# Native PowerPC G3/G4/G5 Open Firmware bare-metal OS (ZERO PowerPC emulation!)
baremetal-ppc:
	$(MAKE) -C baremetal PLATFORM=ofw_ppc all
	@ls -lh baremetal/build/ofw_ppc/classicmac-os.elf

baremetal-ppc-qemu: baremetal-ppc
	$(MAKE) -C baremetal PLATFORM=ofw_ppc run-qemu-g4

# Intel Mac / MacBook UEFI PE32+ bare-metal OS (BOOTX64.EFI)
baremetal-uefi:
	$(MAKE) -C baremetal PLATFORM=uefi_mac_x86_64 all
	@ls -lh baremetal/build/uefi_mac_x86_64/BOOTX64.EFI

baremetal-uefi-qemu: baremetal-uefi
	$(MAKE) -C baremetal PLATFORM=uefi_mac_x86_64 run-qemu

# Raspberry Pi 3B / 4B AArch64 bare-metal OS (kernel8.img)
baremetal-rpi:
	$(MAKE) -C baremetal PLATFORM=rpi_aarch64 all
	@ls -lh baremetal/build/rpi_aarch64/kernel8.img

baremetal-rpi-qemu: baremetal-rpi
	$(MAKE) -C baremetal PLATFORM=rpi_aarch64 run-qemu

# Build clean-room Classic Mac .bin (MacBinary II) & mountable HFS .dsk app suite
mac-packages: linux
	$(BUILD_LINUX)/macpkg --build-suite $(BUILD_LINUX)/mac_packages
	@ls -lh $(BUILD_LINUX)/mac_packages

apps: macpaint-linux macpaint-win64 simpletext-linux simpletext-win64 \
      calculator-linux calculator-win64 movieplayer-linux movieplayer-win64 \
      script-editor-linux script-editor-win64 disk-first-aid-linux disk-first-aid-win64 \
      system-profiler-linux system-profiler-win64 iron-crusade-linux iron-crusade-win64

test: linux
	$(CTEST) --test-dir $(BUILD_LINUX) --output-on-failure

# Full multi-platform release verification matrix (Linux x64, Win64, m68k BE, PowerPC BE + standalone apps + tests)
check-all: test macweb-linux macweb-proxy win64 macweb-win64 macweb-m68k-linux macweb-ppc-linux apps

clean:
	rm -rf $(BUILD_LINUX) $(BUILD_WIN64) $(BUILD_MACWEB_LINUX) $(BUILD_MACWEB_PROXY) \
		$(BUILD_MACWEB_WIN64) $(BUILD_MACWEB_PPC) $(BUILD_MACWEB_M68K) $(BUILD_MACWEB_PPCL) \
		$(BUILD_MACPAINT_LINUX) $(BUILD_MACPAINT_WIN64) $(BUILD_SIMPLETEXT_LINUX) $(BUILD_SIMPLETEXT_WIN64) \
		$(BUILD_CALC_LINUX) $(BUILD_CALC_WIN64) $(BUILD_MOVIE_LINUX) $(BUILD_MOVIE_WIN64) \
		$(BUILD_SCRIPT_LINUX) $(BUILD_SCRIPT_WIN64) $(BUILD_DFA_LINUX) $(BUILD_DFA_WIN64) \
		$(BUILD_PROF_LINUX) $(BUILD_PROF_WIN64) $(BUILD_IR40_LINUX) $(BUILD_IR40_WIN64) build
	$(MAKE) -C baremetal clean
