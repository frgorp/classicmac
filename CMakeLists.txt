cmake_minimum_required(VERSION 3.16)
project(classicmac VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

include(FetchContent)

# Minimal static FLTK 1.4.5 build with self-contained OpenGL support (zero external runtime DLLs)
set(FLTK_BUILD_TEST OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_FLUID OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_FLTK_OPTIONS OFF CACHE BOOL "" FORCE)
set(FLTK_BUILD_GL ON CACHE BOOL "" FORCE)
set(FLTK_BUILD_FORMS OFF CACHE BOOL "" FORCE)
set(FLTK_OPTION_PRINT_SUPPORT OFF CACHE BOOL "" FORCE)
set(FLTK_OPTION_SVG OFF CACHE BOOL "" FORCE)
set(FLTK_USE_SYSTEM_LIBPNG OFF CACHE BOOL "" FORCE)
set(FLTK_USE_SYSTEM_LIBJPEG OFF CACHE BOOL "" FORCE)
set(FLTK_USE_SYSTEM_ZLIB OFF CACHE BOOL "" FORCE)

if(UNIX AND NOT APPLE AND NOT DEFINED FLTK_BACKEND_WAYLAND)
    # Use X11 by default so Linux builds succeed with just libx11-dev + libgl-dev
    set(FLTK_BACKEND_WAYLAND OFF CACHE BOOL "" FORCE)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/fltk-1.4.5/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_FLTK "${CMAKE_CURRENT_SOURCE_DIR}/.deps/fltk-1.4.5" CACHE PATH "" FORCE)
endif()

FetchContent_Declare(
    fltk
    GIT_REPOSITORY https://github.com/fltk/fltk.git
    GIT_TAG        release-1.4.5
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(fltk)

# Avoid unnecessary -lGLU link failure on Linux systems that have libGL without libGLU
if(UNIX AND NOT APPLE AND TARGET fltk_gl AND NOT OPENGL_glu_LIBRARY)
    get_target_property(_fltk_gl_libs fltk_gl INTERFACE_LINK_LIBRARIES)
    if(_fltk_gl_libs)
        list(FILTER _fltk_gl_libs EXCLUDE REGEX "^(-l)?GLU$|glu32")
        set_target_properties(fltk_gl PROPERTIES INTERFACE_LINK_LIBRARIES "${_fltk_gl_libs}")
    endif()
endif()

# litehtml v0.9 (BSD-3-Clause HTML/CSS layout engine + bundled gumbo parser)
set(LITEHTML_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(EXTERNAL_GUMBO OFF CACHE BOOL "" FORCE)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/litehtml/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_LITEHTML "${CMAKE_CURRENT_SOURCE_DIR}/.deps/litehtml" CACHE PATH "" FORCE)
endif()
FetchContent_Declare(
    litehtml
    GIT_REPOSITORY https://github.com/litehtml/litehtml.git
    GIT_TAG        v0.9
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(litehtml)

# QuickJS-ng v0.8.0 (MIT embedded ES2023 JavaScript engine - compiled directly as a clean static lib)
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

# GoogleTest (local project .deps/googletest or fetched automatically)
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

add_library(classicmac_core STATIC
    src/memory.cpp
    src/m68k.cpp
    src/fonts.cpp
    src/quickdraw.cpp
    src/resource_mgr.cpp
    src/disk_loader.cpp
    src/http_client.cpp
    src/web_engine.cpp
    src/toolbox.cpp
    src/m68k_asm.cpp
    src/mac_desktop.cpp
    src/mem_inspector.cpp
    src/shader_pipeline.cpp
)
target_include_directories(classicmac_core PUBLIC src)
target_link_libraries(classicmac_core PUBLIC litehtml qjs)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(classicmac_core PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
if(WIN32)
    target_compile_definitions(classicmac_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(classicmac_core PUBLIC winhttp)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(classicmac_core PUBLIC ${CMAKE_DL_LIBS} m Threads::Threads)
endif()

add_executable(classicmac
    src/gl_screen.cpp
    src/fltk_app.cpp
    src/main.cpp
)
target_include_directories(classicmac PRIVATE src)
target_link_libraries(classicmac PRIVATE classicmac_core fltk::gl fltk::fltk)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(classicmac PRIVATE -Wall -Wextra -Wno-unused-parameter -ffunction-sections -fdata-sections)
    target_link_options(classicmac PRIVATE -Wl,--gc-sections)
endif()

if(WIN32)
    target_compile_definitions(classicmac PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(classicmac PRIVATE
        opengl32 comctl32 ole32 uuid gdi32 gdiplus comdlg32 winspool shell32 ws2_32
    )
    if(MINGW)
        target_link_options(classicmac PRIVATE -static -static-libgcc -static-libstdc++ -mwindows)
    endif()
else()
    target_link_libraries(classicmac PRIVATE GL Threads::Threads)
endif()

enable_testing()
add_executable(test_classicmac tests/test_classicmac.cpp)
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
