# =========================================================================
# PowerPC 32-bit Big-Endian (powerpc-linux-gnu) Cross-Compile Toolchain
# =========================================================================
# Uses user-space cross-toolchain in $HOME/.local/cross (or system PATH /
# -DPPC_TOOLCHAIN_ROOT=/path/to/cross).
#
# Usage:
#   cmake -S browser -B build-macweb-ppc-linux -DCMAKE_BUILD_TYPE=Release \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-ppc-linux.cmake \
#     -DMACWEB_HEADLESS_ONLY=ON
#   cmake --build build-macweb-ppc-linux -j$(nproc)

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR powerpc)

if(NOT DEFINED PPC_TOOLCHAIN_ROOT)
    if(DEFINED ENV{PPC_TOOLCHAIN_ROOT})
        set(PPC_TOOLCHAIN_ROOT "$ENV{PPC_TOOLCHAIN_ROOT}")
    elseif(EXISTS "$ENV{HOME}/.local/cross/bin/powerpc-linux-gnu-g++")
        set(PPC_TOOLCHAIN_ROOT "$ENV{HOME}/.local/cross")
    else()
        set(PPC_TOOLCHAIN_ROOT "/usr")
    endif()
endif()

if(EXISTS "${PPC_TOOLCHAIN_ROOT}/bin/powerpc-linux-gnu-gcc")
    set(CMAKE_C_COMPILER   "${PPC_TOOLCHAIN_ROOT}/bin/powerpc-linux-gnu-gcc")
    set(CMAKE_CXX_COMPILER "${PPC_TOOLCHAIN_ROOT}/bin/powerpc-linux-gnu-g++")
    set(CMAKE_AR           "${PPC_TOOLCHAIN_ROOT}/bin/powerpc-linux-gnu-ar" CACHE FILEPATH "")
    set(CMAKE_RANLIB       "${PPC_TOOLCHAIN_ROOT}/bin/powerpc-linux-gnu-ranlib" CACHE FILEPATH "")
    set(CMAKE_STRIP        "${PPC_TOOLCHAIN_ROOT}/bin/powerpc-linux-gnu-strip" CACHE FILEPATH "")
else()
    set(CMAKE_C_COMPILER   powerpc-linux-gnu-gcc)
    set(CMAKE_CXX_COMPILER powerpc-linux-gnu-g++)
endif()

if(EXISTS "${PPC_TOOLCHAIN_ROOT}/usr/powerpc-linux-gnu")
    set(CMAKE_FIND_ROOT_PATH "${PPC_TOOLCHAIN_ROOT}/usr/powerpc-linux-gnu")
else()
    set(CMAKE_FIND_ROOT_PATH "/usr/powerpc-linux-gnu")
endif()

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
