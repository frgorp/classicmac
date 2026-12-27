BUILD_LINUX ?= build-linux
BUILD_WIN64 ?= build-win64
JOBS        ?= $(shell nproc 2>/dev/null || echo 4)

.PHONY: all linux win64 test clean

all: linux win64

linux:
	cmake -S . -B $(BUILD_LINUX) -DCMAKE_BUILD_TYPE=Release
	cmake --build $(BUILD_LINUX) -j$(JOBS)
	@ls -lh $(BUILD_LINUX)/classicmac

win64:
	cmake -S . -B $(BUILD_WIN64) -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-mingw64.cmake
	cmake --build $(BUILD_WIN64) -j$(JOBS)
	@ls -lh $(BUILD_WIN64)/classicmac.exe

test: linux
	ctest --test-dir $(BUILD_LINUX) --output-on-failure

clean:
	rm -rf $(BUILD_LINUX) $(BUILD_WIN64) build
