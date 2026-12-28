# =========================================================================
# Retro68 Motorola 68k Classic Mac OS (System 7.1 - 8.1) Cross Toolchain
# =========================================================================
# Requires Retro68 built with the m68k target (`m68k-apple-macos`):
#   https://github.com/autc04/Retro68
#
# Usage (Mode 1: Companion Proxy Client — recommended for 68k Macs):
#   cmake -S browser -B build-macweb-m68k-retro68 \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-m68k-retro68.cmake \
#     -DRETRO68_TOOLCHAIN_ROOT=/path/to/Retro68-build/toolchain \
#     -DMACWEB_NETWORK_MODE=PROXY \
#     -DMACWEB_PROXY_URL=http://192.168.1.10:8080

if(NOT DEFINED RETRO68_TOOLCHAIN_ROOT)
    if(DEFINED ENV{RETRO68_TOOLCHAIN_ROOT})
        set(RETRO68_TOOLCHAIN_ROOT "$ENV{RETRO68_TOOLCHAIN_ROOT}")
    else()
        set(RETRO68_TOOLCHAIN_ROOT "/opt/Retro68/toolchain")
    endif()
endif()

if(EXISTS "${RETRO68_TOOLCHAIN_ROOT}/cmake/retro68.toolchain.cmake")
    include("${RETRO68_TOOLCHAIN_ROOT}/cmake/retro68.toolchain.cmake")
else()
    set(CMAKE_SYSTEM_NAME Generic)
    set(CMAKE_SYSTEM_PROCESSOR m68k)
    set(CMAKE_C_COMPILER   "${RETRO68_TOOLCHAIN_ROOT}/bin/m68k-apple-macos-gcc")
    set(CMAKE_CXX_COMPILER "${RETRO68_TOOLCHAIN_ROOT}/bin/m68k-apple-macos-g++")
    set(CMAKE_FIND_ROOT_PATH "${RETRO68_TOOLCHAIN_ROOT}/m68k-apple-macos")
    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
endif()

set(MACWEB_REAL_MACOS ON CACHE BOOL "Build for real Classic Mac OS (Retro68 m68k)" FORCE)
set(MACWEB_WIDGET_BACKEND "NATIVE_MACOS" CACHE STRING "" FORCE)
