BUILD_LINUX        ?= build-linux
BUILD_WIN64        ?= build-win64
BUILD_MACWEB_LINUX ?= build-macweb-linux
BUILD_MACWEB_PROXY ?= build-macweb-proxy
BUILD_MACWEB_WIN64 ?= build-macweb-win64
BUILD_MACWEB_PPC   ?= build-macweb-ppc
MACWEB_PROXY_URL   ?= http://127.0.0.1:8080
MACWEB_MODE        ?= STANDALONE
MACWEB_WIDGETS     ?= TOOLBOX_EMU
JOBS               ?= $(shell nproc 2>/dev/null || echo 4)

.PHONY: all linux win64 macweb-linux macweb-proxy macweb-win64 macweb-ppc test clean

all: linux win64

linux:
	cmake -S . -B $(BUILD_LINUX) -DCMAKE_BUILD_TYPE=Release \
		-DMACWEB_NETWORK_MODE=$(MACWEB_MODE) -DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	cmake --build $(BUILD_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_LINUX)/classicmac

win64:
	cmake -S . -B $(BUILD_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-mingw64.cmake \
		-DMACWEB_NETWORK_MODE=$(MACWEB_MODE) -DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	cmake --build $(BUILD_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_WIN64)/classicmac.exe

# Standalone MacWeb browser (Mode 3: Standalone Direct TLS by default)
macweb-linux:
	cmake -S browser -B $(BUILD_MACWEB_LINUX) -DCMAKE_BUILD_TYPE=Release \
		-DMACWEB_NETWORK_MODE=STANDALONE -DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	cmake --build $(BUILD_MACWEB_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_MACWEB_LINUX)/macweb
	@$(BUILD_MACWEB_LINUX)/macweb --version

# Standalone MacWeb browser configured for Mode 1 (Companion Proxy)
macweb-proxy:
	cmake -S browser -B $(BUILD_MACWEB_PROXY) -DCMAKE_BUILD_TYPE=Release \
		-DMACWEB_NETWORK_MODE=PROXY -DMACWEB_PROXY_URL="$(MACWEB_PROXY_URL)" \
		-DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	cmake --build $(BUILD_MACWEB_PROXY) -j$(JOBS)
	@ls -lh $(BUILD_MACWEB_PROXY)/macweb
	@$(BUILD_MACWEB_PROXY)/macweb --version

# Standalone MacWeb Windows x64 static cross-compile
macweb-win64:
	cmake -S browser -B $(BUILD_MACWEB_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-mingw64.cmake \
		-DMACWEB_NETWORK_MODE=$(MACWEB_MODE) -DMACWEB_PROXY_URL="$(MACWEB_PROXY_URL)" \
		-DMACWEB_WIDGET_BACKEND=$(MACWEB_WIDGETS)
	cmake --build $(BUILD_MACWEB_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_MACWEB_WIN64)/macweb.exe

# Standalone MacWeb PowerPC Classic Mac OS 7.5.5 - 9.2.2 (requires Retro68 PPC toolchain)
macweb-ppc:
	cmake -S browser -B $(BUILD_MACWEB_PPC) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=$(CURDIR)/cmake/toolchain-ppc-retro68.cmake \
		-DMACWEB_NETWORK_MODE=$(MACWEB_MODE) -DMACWEB_PROXY_URL="$(MACWEB_PROXY_URL)"
	cmake --build $(BUILD_MACWEB_PPC) -j$(JOBS)

test: linux
	ctest --test-dir $(BUILD_LINUX) --output-on-failure

clean:
	rm -rf $(BUILD_LINUX) $(BUILD_WIN64) $(BUILD_MACWEB_LINUX) $(BUILD_MACWEB_PROXY) \
		$(BUILD_MACWEB_WIN64) $(BUILD_MACWEB_PPC) build
