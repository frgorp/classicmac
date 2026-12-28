# =========================================================================
# Motorola 68k (m68k-linux-gnu) Cross-Compile Toolchain for MacWeb
# =========================================================================
# Uses user-space cross-toolchain in $HOME/.local/cross (or system PATH /
# -DM68K_TOOLCHAIN_ROOT=/path/to/cross).
#
# Usage:
#   cmake -S browser -B build-macweb-m68k -DCMAKE_BUILD_TYPE=Release \
#     -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-m68k-linux.cmake \
#     -DMACWEB_HEADLESS_ONLY=ON
#   cmake --build build-macweb-m68k -j$(nproc)

set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR m68k)

if(NOT DEFINED M68K_TOOLCHAIN_ROOT)
    if(DEFINED ENV{M68K_TOOLCHAIN_ROOT})
        set(M68K_TOOLCHAIN_ROOT "$ENV{M68K_TOOLCHAIN_ROOT}")
    elseif(EXISTS "$ENV{HOME}/.local/cross/bin/m68k-linux-gnu-g++")
        set(M68K_TOOLCHAIN_ROOT "$ENV{HOME}/.local/cross")
    else()
        set(M68K_TOOLCHAIN_ROOT "/usr")
    endif()
endif()

if(EXISTS "${M68K_TOOLCHAIN_ROOT}/bin/m68k-linux-gnu-gcc")
    set(CMAKE_C_COMPILER   "${M68K_TOOLCHAIN_ROOT}/bin/m68k-linux-gnu-gcc")
    set(CMAKE_CXX_COMPILER "${M68K_TOOLCHAIN_ROOT}/bin/m68k-linux-gnu-g++")
    set(CMAKE_AR           "${M68K_TOOLCHAIN_ROOT}/bin/m68k-linux-gnu-ar" CACHE FILEPATH "")
    set(CMAKE_RANLIB       "${M68K_TOOLCHAIN_ROOT}/bin/m68k-linux-gnu-ranlib" CACHE FILEPATH "")
    set(CMAKE_STRIP        "${M68K_TOOLCHAIN_ROOT}/bin/m68k-linux-gnu-strip" CACHE FILEPATH "")
else()
    set(CMAKE_C_COMPILER   m68k-linux-gnu-gcc)
    set(CMAKE_CXX_COMPILER m68k-linux-gnu-g++)
endif()

if(EXISTS "${M68K_TOOLCHAIN_ROOT}/usr/m68k-linux-gnu")
    set(CMAKE_FIND_ROOT_PATH "${M68K_TOOLCHAIN_ROOT}/usr/m68k-linux-gnu")
else()
    set(CMAKE_FIND_ROOT_PATH "/usr/m68k-linux-gnu")
endif()

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
