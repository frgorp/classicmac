cmake_minimum_required(VERSION 3.16)
project(macweb VERSION 7.5.5 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

# =========================================================================
# MacWeb Standalone Browser Build Configuration
# =========================================================================
# Network Mode:
#   STANDALONE (Mode 3, default): Direct HTTPS / on-device TLS 1.2/1.3
#   PROXY      (Mode 1)         : Thin client via plain-HTTP companion proxy
set(MACWEB_NETWORK_MODE "STANDALONE" CACHE STRING "Network mode: STANDALONE (Mode 3) or PROXY (Mode 1)")
set_property(CACHE MACWEB_NETWORK_MODE PROPERTY STRINGS STANDALONE PROXY)

set(MACWEB_PROXY_URL "http://127.0.0.1:8080" CACHE STRING "Default companion proxy URL when MACWEB_NETWORK_MODE=PROXY")

# Pluggable UI Widget Framework Adapter:
#   TOOLBOX_EMU  : Classic Mac OS Control Manager + TextEdit emulation (default)
#   QD_FLAT      : Minimalist flat QuickDraw widgets
#   NATIVE_MACOS : Real Mac OS Toolbox (PowerPC / 68k Retro68 builds)
set(MACWEB_WIDGET_BACKEND "TOOLBOX_EMU" CACHE STRING "UI widget adapter: TOOLBOX_EMU, QD_FLAT, or NATIVE_MACOS")
set_property(CACHE MACWEB_WIDGET_BACKEND PROPERTY STRINGS TOOLBOX_EMU QD_FLAT NATIVE_MACOS)

option(MACWEB_REAL_MACOS "Build native Classic Mac OS (Retro68 PowerPC / 68k) executable" OFF)
option(MACWEB_HAS_MBEDTLS "Link mbedTLS for on-device Mode 3 HTTPS on Classic Mac OS (PPC)" OFF)
option(MACWEB_HEADLESS_ONLY "Build standalone MacWeb without SDL2/OpenGL (headless CLI/cross targets)" OFF)

set(CLASSICMAC_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

include(FetchContent)

# Translate CMake string options to numeric compile macros in src/macweb_config.h
if(MACWEB_NETWORK_MODE STREQUAL "PROXY")
    set(MACWEB_NET_MODE_DEF 1)
    set(MACWEB_MODE_DESC "Mode 1 (Companion Proxy -> ${MACWEB_PROXY_URL})")
else()
    set(MACWEB_NET_MODE_DEF 3)
    set(MACWEB_MODE_DESC "Mode 3 (Standalone Direct HTTPS / On-Device TLS)")
endif()

if(MACWEB_WIDGET_BACKEND STREQUAL "QD_FLAT")
    set(MACWEB_WIDGET_DEF 2)
elseif(MACWEB_WIDGET_BACKEND STREQUAL "NATIVE_MACOS" OR MACWEB_REAL_MACOS)
    set(MACWEB_WIDGET_DEF 3)
else()
    set(MACWEB_WIDGET_DEF 1)
endif()

message(STATUS "============================================================")
message(STATUS "MacWeb Standalone Configuration:")
message(STATUS "  Network Mode   : ${MACWEB_MODE_DESC}")
message(STATUS "  Widget Backend : ${MACWEB_WIDGET_BACKEND}")
message(STATUS "  Real Mac OS    : ${MACWEB_REAL_MACOS}")
message(STATUS "============================================================")

# --- litehtml (Modern HTML/CSS layout: Grid, Flexbox, var(), calc(), SVG, gradients, shadows + gumbo) ---
if(NOT TARGET litehtml)
    set(LITEHTML_BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(LITEHTML_ENABLE_LINT OFF CACHE BOOL "" FORCE)
    set(EXTERNAL_GUMBO OFF CACHE BOOL "" FORCE)
    if(EXISTS "${CLASSICMAC_ROOT}/.deps/litehtml/src/el_svg.cpp")
        set(FETCHCONTENT_SOURCE_DIR_LITEHTML "${CLASSICMAC_ROOT}/.deps/litehtml" CACHE PATH "" FORCE)
    endif()
    FetchContent_Declare(
        litehtml
        GIT_REPOSITORY https://github.com/litehtml/litehtml.git
        GIT_TAG        13a32c7e366eb5cabf024e831be34b4047003777
    )
    FetchContent_MakeAvailable(litehtml)
endif()

# --- QuickJS-ng v0.8.0 (embedded JS) ---
if(NOT TARGET qjs)
    if(EXISTS "${CLASSICMAC_ROOT}/.deps/quickjs/quickjs.c")
        set(QUICKJS_SRC_DIR "${CLASSICMAC_ROOT}/.deps/quickjs")
    else()
        FetchContent_Declare(
            quickjs_src
            GIT_REPOSITORY https://github.com/quickjs-ng/quickjs.git
            GIT_TAG        v0.8.0
            GIT_SHALLOW    TRUE
        )
        FetchContent_Populate(quickjs_src)
        set(QUICKJS_SRC_DIR "${quickjs_src_SOURCE_DIR}")
    endif()
    add_library(qjs STATIC
        "${QUICKJS_SRC_DIR}/cutils.c"
        "${QUICKJS_SRC_DIR}/libbf.c"
        "${QUICKJS_SRC_DIR}/libregexp.c"
        "${QUICKJS_SRC_DIR}/libunicode.c"
        "${QUICKJS_SRC_DIR}/quickjs.c"
    )
    target_include_directories(qjs PUBLIC "${QUICKJS_SRC_DIR}")
    target_compile_definitions(qjs PRIVATE _GNU_SOURCE)
    if(WIN32)
        target_compile_definitions(qjs PRIVATE WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0602)
    endif()
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(qjs PRIVATE -w -funsigned-char)
    endif()
endif()

# --- stb_image ---
if(EXISTS "${CLASSICMAC_ROOT}/.deps/stb/stb_image.h")
    set(STB_INC_DIR "${CLASSICMAC_ROOT}/.deps/stb")
else()
    FetchContent_Declare(
        stb_src
        GIT_REPOSITORY https://github.com/nothings/stb.git
        GIT_TAG        master
        GIT_SHALLOW    TRUE
    )
    FetchContent_Populate(stb_src)
    set(STB_INC_DIR "${stb_src_SOURCE_DIR}")
endif()

# =========================================================================
# Reusable `macweb_core` Library (Browser engine in browser/src/ + shared QD)
# =========================================================================
add_library(macweb_core STATIC
    "${CLASSICMAC_ROOT}/src/memory.cpp"
    "${CLASSICMAC_ROOT}/src/fonts.cpp"
    "${CLASSICMAC_ROOT}/src/quickdraw.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/mac_toolbox_ui.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ui_widget_adapter.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/http_client.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/web_svg_math.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/web_crypto.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/web_css_preprocess.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/web_engine.cpp"
)
target_include_directories(macweb_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CLASSICMAC_ROOT}/src"
    PRIVATE "${STB_INC_DIR}"
)
target_link_libraries(macweb_core PUBLIC litehtml qjs)
target_compile_definitions(macweb_core PUBLIC
    MACWEB_NETWORK_MODE=${MACWEB_NET_MODE_DEF}
    MACWEB_DEFAULT_PROXY_URL="${MACWEB_PROXY_URL}"
    MACWEB_WIDGET_BACKEND=${MACWEB_WIDGET_DEF}
)

if(MACWEB_REAL_MACOS)
    target_compile_definitions(macweb_core PUBLIC MACWEB_REAL_MACOS=1 MACWEB_NO_THREADS=1)
    if(MACWEB_HAS_MBEDTLS)
        target_compile_definitions(macweb_core PUBLIC MACWEB_HAS_MBEDTLS=1)
        find_package(MbedTLS QUIET)
        if(MbedTLS_FOUND)
            target_link_libraries(macweb_core PUBLIC MbedTLS::mbedtls MbedTLS::mbedx509 MbedTLS::mbedcrypto)
        endif()
    endif()
elseif(WIN32)
    target_compile_definitions(macweb_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(macweb_core PUBLIC winhttp)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(macweb_core PUBLIC ${CMAKE_DL_LIBS} m Threads::Threads)
    # 32-bit targets (m68k, 32-bit PowerPC, ARM, MIPS) need libatomic for 64-bit std::atomic / QuickJS Atomics
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(m68k|powerpc|ppc|arm|mips)")
        target_link_libraries(macweb_core PUBLIC atomic)
    endif()
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(macweb_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

# =========================================================================
# Standalone `macweb` Executable (PPC Retro68 OR Linux/Windows SDL2)
# =========================================================================
if(MACWEB_REAL_MACOS)
    # Retro68 PowerPC Classic Mac OS application (.bin / .dsk via add_application when available)
    if(COMMAND add_application)
        add_application(macweb
            "${CMAKE_CURRENT_SOURCE_DIR}/src/ppc_macos_main.cpp"
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/macweb.r"
        )
    else()
        add_executable(macweb "${CMAKE_CURRENT_SOURCE_DIR}/src/ppc_macos_main.cpp")
    endif()
    target_link_libraries(macweb PRIVATE macweb_core)
elseif(MACWEB_HEADLESS_ONLY)
    add_executable(macweb "${CMAKE_CURRENT_SOURCE_DIR}/src/macweb_main.cpp")
    target_include_directories(macweb PRIVATE "${STB_INC_DIR}")
    target_link_libraries(macweb PRIVATE macweb_core)
    target_compile_definitions(macweb PRIVATE MACWEB_HEADLESS_ONLY=1)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(macweb PRIVATE -Wall -Wextra -Wno-unused-parameter -ffunction-sections -fdata-sections)
        target_link_options(macweb PRIVATE -Wl,--gc-sections)
    endif()
else()
    # Static SDL2 for desktop standalone MacWeb
    if(NOT TARGET SDL2::SDL2-static)
        set(SDL_SHARED OFF CACHE BOOL "" FORCE)
        set(SDL_STATIC ON CACHE BOOL "" FORCE)
        set(SDL_TEST OFF CACHE BOOL "" FORCE)
        set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
        set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "" FORCE)
        set(SDL_AUDIO ON CACHE BOOL "" FORCE)
        set(SDL_HAPTIC OFF CACHE BOOL "" FORCE)
        set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE)
        set(SDL_VIRTUAL_JOYSTICK OFF CACHE BOOL "" FORCE)
        set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
        set(SDL_POWER OFF CACHE BOOL "" FORCE)
        set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
        set(SDL_VULKAN OFF CACHE BOOL "" FORCE)
        set(SDL_OPENGLES OFF CACHE BOOL "" FORCE)
        set(SDL_LIBSAMPLERATE OFF CACHE BOOL "" FORCE)
        if(UNIX AND NOT APPLE)
            set(SDL_WAYLAND OFF CACHE BOOL "" FORCE)
            set(SDL_KMSDRM OFF CACHE BOOL "" FORCE)
            set(SDL_DBUS OFF CACHE BOOL "" FORCE)
            set(SDL_IBUS OFF CACHE BOOL "" FORCE)
            set(SDL_UDEV OFF CACHE BOOL "" FORCE)
            find_file(_SYS_XEXT_H NAMES "X11/extensions/Xext.h")
            if(NOT _SYS_XEXT_H)
                set(HAVE_XEXT_H "${CLASSICMAC_ROOT}/cmake/x11_compat/X11/extensions/Xext.h" CACHE FILEPATH "" FORCE)
                include_directories(SYSTEM "${CLASSICMAC_ROOT}/cmake/x11_compat")
            endif()
        endif()
        if(EXISTS "${CLASSICMAC_ROOT}/.deps/sdl2/CMakeLists.txt")
            set(FETCHCONTENT_SOURCE_DIR_SDL2 "${CLASSICMAC_ROOT}/.deps/sdl2" CACHE PATH "" FORCE)
        endif()
        FetchContent_Declare(
            sdl2
            GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
            GIT_TAG        release-2.32.4
            GIT_SHALLOW    TRUE
        )
        FetchContent_MakeAvailable(sdl2)
    endif()

    set(MACWEB_APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/macweb_main.cpp")
    if(WIN32)
        list(APPEND MACWEB_APP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/resources/macweb.rc")
    endif()
    add_executable(macweb ${MACWEB_APP_SOURCES})
    target_include_directories(macweb PRIVATE "${STB_INC_DIR}")
    target_link_libraries(macweb PRIVATE macweb_core SDL2::SDL2-static)
    target_compile_definitions(macweb PRIVATE SDL_MAIN_HANDLED)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(macweb PRIVATE -Wall -Wextra -Wno-unused-parameter -ffunction-sections -fdata-sections)
        target_link_options(macweb PRIVATE -Wl,--gc-sections)
    endif()
    if(WIN32)
        target_compile_definitions(macweb PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(macweb PRIVATE opengl32)
        if(MINGW)
            target_link_options(macweb PRIVATE -static -static-libgcc -static-libstdc++ -mwindows)
        endif()
    elseif(APPLE)
        target_link_libraries(macweb PRIVATE "-framework OpenGL" "-framework Cocoa" Threads::Threads)
    else()
        target_link_libraries(macweb PRIVATE GL Threads::Threads)
    endif()
endif()
