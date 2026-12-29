cmake_minimum_required(VERSION 3.16)
project(classicmac VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

set(_CLASSICMAC_IPO_OK FALSE)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    include(CheckIPOSupported)
    check_ipo_supported(RESULT _CLASSICMAC_IPO_OK OUTPUT _CLASSICMAC_IPO_ERR)
endif()

include(FetchContent)

# =========================================================================
# Self-contained Static SDL2 2.32.4 (Windowing, Input, OpenGL & Audio)
# =========================================================================
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "" FORCE)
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
        set(HAVE_XEXT_H "${CMAKE_CURRENT_SOURCE_DIR}/cmake/x11_compat/X11/extensions/Xext.h" CACHE FILEPATH "" FORCE)
        include_directories(SYSTEM "${CMAKE_CURRENT_SOURCE_DIR}/cmake/x11_compat")
    endif()
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/sdl2/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_SDL2 "${CMAKE_CURRENT_SOURCE_DIR}/.deps/sdl2" CACHE PATH "" FORCE)
endif()

FetchContent_Declare(
    sdl2
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        release-2.32.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(sdl2)

# =========================================================================
# Dear ImGui v1.91.8-docking (Multi-viewport tool windows & menus on OpenGL)
# =========================================================================
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/imgui/imgui.cpp")
    set(IMGUI_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.deps/imgui")
else()
    FetchContent_Declare(
        imgui_src
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG        v1.91.8-docking
        GIT_SHALLOW    TRUE
    )
    FetchContent_Populate(imgui_src)
    set(IMGUI_SRC_DIR "${imgui_src_SOURCE_DIR}")
endif()

add_library(imgui STATIC
    "${IMGUI_SRC_DIR}/imgui.cpp"
    "${IMGUI_SRC_DIR}/imgui_draw.cpp"
    "${IMGUI_SRC_DIR}/imgui_tables.cpp"
    "${IMGUI_SRC_DIR}/imgui_widgets.cpp"
    "${IMGUI_SRC_DIR}/backends/imgui_impl_sdl2.cpp"
    "${IMGUI_SRC_DIR}/backends/imgui_impl_opengl2.cpp"
)
target_include_directories(imgui PUBLIC "${IMGUI_SRC_DIR}" "${IMGUI_SRC_DIR}/backends")
target_link_libraries(imgui PUBLIC SDL2::SDL2-static)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(imgui PRIVATE -w)
endif()

# =========================================================================
# litehtml (Modern HTML/CSS layout: Grid, Flexbox, var(), calc(), SVG, gradients + gumbo)
# =========================================================================
set(LITEHTML_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(LITEHTML_ENABLE_LINT OFF CACHE BOOL "" FORCE)
set(EXTERNAL_GUMBO OFF CACHE BOOL "" FORCE)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/litehtml/src/el_svg.cpp")
    set(FETCHCONTENT_SOURCE_DIR_LITEHTML "${CMAKE_CURRENT_SOURCE_DIR}/.deps/litehtml" CACHE PATH "" FORCE)
endif()
FetchContent_Declare(
    litehtml
    GIT_REPOSITORY https://github.com/litehtml/litehtml.git
    GIT_TAG        13a32c7e366eb5cabf024e831be34b4047003777
)
FetchContent_MakeAvailable(litehtml)

# =========================================================================
# QuickJS-ng v0.8.0 (MIT embedded ES2023 JavaScript engine)
# =========================================================================
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/quickjs/quickjs.c")
    set(QUICKJS_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.deps/quickjs")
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

# =========================================================================
# GoogleTest (local project .deps/googletest or fetched automatically)
# =========================================================================
set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/googletest/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_GOOGLETEST "${CMAKE_CURRENT_SOURCE_DIR}/.deps/googletest" CACHE PATH "" FORCE)
endif()

FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.15.2
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(googletest)

# =========================================================================
# stb_image (Public Domain / MIT single-header PNG/JPEG/GIF/BMP decoder)
# =========================================================================
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/stb/stb_image.h")
    set(STB_INC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.deps/stb")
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
# MacWeb Browser Configuration (shared by ClassicMac + standalone MacWeb)
# =========================================================================
set(MACWEB_NETWORK_MODE "STANDALONE" CACHE STRING "Network mode: STANDALONE (Mode 3) or PROXY (Mode 1)")
set_property(CACHE MACWEB_NETWORK_MODE PROPERTY STRINGS STANDALONE PROXY)
set(MACWEB_PROXY_URL "http://127.0.0.1:8080" CACHE STRING "Default companion proxy URL for Mode 1 (PROXY)")
set(MACWEB_WIDGET_BACKEND "TOOLBOX_EMU" CACHE STRING "UI widget adapter: TOOLBOX_EMU or QD_FLAT")
set_property(CACHE MACWEB_WIDGET_BACKEND PROPERTY STRINGS TOOLBOX_EMU QD_FLAT)

if(MACWEB_NETWORK_MODE STREQUAL "PROXY")
    set(MACWEB_NET_MODE_DEF 1)
else()
    set(MACWEB_NET_MODE_DEF 3)
endif()
if(MACWEB_WIDGET_BACKEND STREQUAL "QD_FLAT")
    set(MACWEB_WIDGET_DEF 2)
else()
    set(MACWEB_WIDGET_DEF 1)
endif()

option(CLASSICMAC_WITH_PPC_DEMOS "Build and register modular PowerPC showcase/arcade demos (apps/ppc_demos)" ON)

# =========================================================================
# MacWeb Browser Engine Library (self-contained in browser/src/)
# =========================================================================
add_library(macweb_engine STATIC
    browser/src/mac_toolbox_ui.cpp
    browser/src/ui_widget_adapter.cpp
    browser/src/http_client.cpp
    browser/src/web_svg_math.cpp
    browser/src/web_crypto.cpp
    browser/src/web_css_preprocess.cpp
    browser/src/web_engine.cpp
)
target_include_directories(macweb_engine PUBLIC browser/src src PRIVATE "${STB_INC_DIR}")
target_link_libraries(macweb_engine PUBLIC litehtml qjs)
target_compile_definitions(macweb_engine PUBLIC
    MACWEB_NETWORK_MODE=${MACWEB_NET_MODE_DEF}
    MACWEB_DEFAULT_PROXY_URL="${MACWEB_PROXY_URL}"
    MACWEB_WIDGET_BACKEND=${MACWEB_WIDGET_DEF}
)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(macweb_engine PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
if(WIN32)
    target_compile_definitions(macweb_engine PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(macweb_engine PUBLIC winhttp)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(macweb_engine PUBLIC ${CMAKE_DL_LIBS} m Threads::Threads)
endif()

# =========================================================================
# ClassicMac Core Library (CPU, Memory, QuickDraw, Toolbox, OS 7.5.5)
# =========================================================================
add_library(classicmac_core STATIC
    src/memory.cpp
    src/m68k.cpp
    src/ppc.cpp
    src/pef_loader.cpp
    src/ppc_toolbox.cpp
    src/fonts.cpp
    src/quickdraw.cpp
    src/color_qd.cpp
    src/pict_decoder.cpp
    src/sane_fp.cpp
    src/mac_vfs.cpp
    src/resource_mgr.cpp
    src/archive_extractor.cpp
    src/emulator_config.cpp
    src/host_volume.cpp
    src/disk_loader.cpp
    src/toolbox.cpp
    src/m68k_asm.cpp
    src/mac_desktop.cpp
    src/desktop_wallpapers.cpp
    src/desktop_control_panels.cpp
    src/desktop_accessories.cpp
    src/mem_inspector.cpp
    src/shader_pipeline.cpp
    src/mac_audio.cpp
)
target_include_directories(classicmac_core PUBLIC src browser/src PRIVATE "${STB_INC_DIR}")
target_link_libraries(classicmac_core PUBLIC macweb_engine SDL2::SDL2-static)
if(CLASSICMAC_WITH_PPC_DEMOS)
    add_subdirectory(apps/ppc_demos)
    target_include_directories(classicmac_core PUBLIC apps/ppc_demos)
    target_link_libraries(classicmac_core PUBLIC classicmac_ppc_apps)
    target_compile_definitions(classicmac_core PUBLIC CLASSICMAC_WITH_PPC_DEMOS=1)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(classicmac_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
if(WIN32)
    target_compile_definitions(classicmac_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN SDL_MAIN_HANDLED)
else()
    target_compile_definitions(classicmac_core PUBLIC SDL_MAIN_HANDLED)
endif()

# =========================================================================
# ClassicMac Executable (SDL2 + OpenGL 2.0 + Dear ImGui)
# =========================================================================
set(CLASSICMAC_APP_SOURCES
    src/file_dialog.cpp
    src/sdl_app.cpp
    src/main.cpp
)
if(WIN32)
    list(APPEND CLASSICMAC_APP_SOURCES resources/classicmac.rc)
endif()
add_executable(classicmac ${CLASSICMAC_APP_SOURCES})
target_include_directories(classicmac PRIVATE src browser/src)
target_link_libraries(classicmac PRIVATE classicmac_core imgui SDL2::SDL2-static)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/wallpapers")
    add_custom_command(TARGET classicmac POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/wallpapers"
            "$<TARGET_FILE_DIR:classicmac>/wallpapers"
        COMMENT "Copying Classic Macintosh wallpapers/ next to classicmac executable"
    )
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/apps/iron_crusade/dist")
    file(GLOB _CLASSICMAC_EXT_APPS
        "${CMAKE_CURRENT_SOURCE_DIR}/apps/iron_crusade/dist/*.pef"
        "${CMAKE_CURRENT_SOURCE_DIR}/apps/iron_crusade/dist/*.dsk"
    )
    add_custom_command(TARGET classicmac POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:classicmac>/mac_apps"
        COMMENT "Ensuring mac_apps/ directory exists next to classicmac executable"
    )
    foreach(_ext_app ${_CLASSICMAC_EXT_APPS})
        add_custom_command(TARGET classicmac POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${_ext_app}"
                "$<TARGET_FILE_DIR:classicmac>/mac_apps"
        )
    endforeach()
endif()
if(_CLASSICMAC_IPO_OK)
    set_property(TARGET macweb_engine classicmac_core classicmac PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(classicmac PRIVATE -Wall -Wextra -Wno-unused-parameter -ffunction-sections -fdata-sections)
    target_link_options(classicmac PRIVATE -Wl,--gc-sections)
endif()

if(WIN32)
    target_compile_definitions(classicmac PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN SDL_MAIN_HANDLED)
    target_link_libraries(classicmac PRIVATE opengl32 comdlg32 shell32)
    if(MINGW)
        target_link_options(classicmac PRIVATE -static -static-libgcc -static-libstdc++ -mwindows)
    endif()
else()
    target_link_libraries(classicmac PRIVATE GL Threads::Threads)
endif()

# =========================================================================
# Unit & Integration Tests (GoogleTest)
# =========================================================================
enable_testing()
add_executable(macpkg
    tools/macpkg/macpkg.cpp
    tools/macpkg/macpkg_cli.cpp
    src/resource_mgr.cpp
)
target_include_directories(macpkg PRIVATE src tools/macpkg)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(macpkg PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

add_executable(test_classicmac
    tests/test_classicmac.cpp
    tests/test_subsystems.cpp
    tests/test_m68k_perf.cpp
    tests/test_color_qd.cpp
    tests/test_ppc.cpp
    tests/test_browser_rendering.cpp
    tests/test_toolbox_apps.cpp
    tests/test_desktop_os755.cpp
    tools/macpkg/macpkg.cpp
    apps/macpaint/src/macpaint_core.cpp
    apps/simpletext/src/simpletext_core.cpp
    apps/calculator/src/calculator_core.cpp
    apps/movieplayer/src/movieplayer_core.cpp
    apps/script_editor/src/script_editor_core.cpp
    apps/disk_first_aid/src/disk_first_aid_core.cpp
    apps/system_profiler/src/system_profiler_core.cpp
)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(test_classicmac PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
target_link_libraries(test_classicmac PRIVATE classicmac_core GTest::gtest_main)
if(WIN32)
    if(MINGW)
        target_link_options(test_classicmac PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
else()
    target_link_libraries(test_classicmac PRIVATE Threads::Threads)
endif()

include(GoogleTest)
if(CMAKE_CROSSCOMPILING)
    add_test(NAME test_classicmac COMMAND test_classicmac)
else()
    gtest_discover_tests(test_classicmac)
endif()
