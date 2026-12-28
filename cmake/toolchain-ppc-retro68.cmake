# =========================================================================
# Retro68 PowerPC Classic Mac OS (7.5.5 - 9.2.2) Cross-Compile Toolchain
# =========================================================================
# Requires Retro68 built with the PowerPC target (`powerpc-apple-macos`):
#   https://github.com/autc04/Retro68
#
# Usage (Mode 3: Standalone On-Device TLS with mbedTLS):
#   cmake -S browser -B build-macweb-ppc \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-ppc-retro68.cmake \
#     -DRETRO68_TOOLCHAIN_ROOT=/path/to/Retro68-build/toolchain \
#     -DMACWEB_NETWORK_MODE=STANDALONE \
#     -DMACWEB_HAS_MBEDTLS=ON
#
# Usage (Mode 1: Companion Proxy Client — zero TLS overhead on early PPC Macs):
#   cmake -S browser -B build-macweb-ppc-proxy \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-ppc-retro68.cmake \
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

# Delegate directly to Retro68's official PowerPC CMake toolchain if present
if(EXISTS "${RETRO68_TOOLCHAIN_ROOT}/cmake/retroppc.toolchain.cmake")
    include("${RETRO68_TOOLCHAIN_ROOT}/cmake/retroppc.toolchain.cmake")
else()
    set(CMAKE_SYSTEM_NAME Generic)
    set(CMAKE_SYSTEM_PROCESSOR powerpc)
    set(CMAKE_C_COMPILER   "${RETRO68_TOOLCHAIN_ROOT}/bin/powerpc-apple-macos-gcc")
    set(CMAKE_CXX_COMPILER "${RETRO68_TOOLCHAIN_ROOT}/bin/powerpc-apple-macos-g++")
    set(CMAKE_FIND_ROOT_PATH "${RETRO68_TOOLCHAIN_ROOT}/powerpc-apple-macos")
    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
endif()

set(MACWEB_REAL_MACOS ON CACHE BOOL "Build for real Classic Mac OS (Retro68 PowerPC)" FORCE)
set(MACWEB_WIDGET_BACKEND "NATIVE_MACOS" CACHE STRING "" FORCE)
