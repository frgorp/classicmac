cmake_minimum_required(VERSION 3.16)
project(classicmac_wasm VERSION 1.0.0 LANGUAGES C CXX)

if(NOT EMSCRIPTEN)
    message(FATAL_ERROR "web/CMakeLists.txt must be configured with emcmake (Emscripten SDK).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)

# Enable native WebAssembly C++ exception handling (supported across Chrome/Firefox/Safari/Node)
# so std::filesystem, std::stoi/stod, and try/catch blocks work instead of calling abort().
add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fwasm-exceptions>)
add_link_options(-fwasm-exceptions)

set(ROOT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(WASM_DIST_DIR "${CMAKE_CURRENT_SOURCE_DIR}/dist" CACHE PATH "Output directory for static WebAssembly site")

include(FetchContent)

# =========================================================================
# litehtml (reuses local .deps/ or build-linux/_deps/ when present)
# =========================================================================
set(LITEHTML_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(LITEHTML_ENABLE_LINT OFF CACHE BOOL "" FORCE)
set(EXTERNAL_GUMBO OFF CACHE BOOL "" FORCE)
if(EXISTS "${ROOT_DIR}/.deps/litehtml/src/el_svg.cpp")
    set(FETCHCONTENT_SOURCE_DIR_LITEHTML "${ROOT_DIR}/.deps/litehtml" CACHE PATH "" FORCE)
elseif(EXISTS "${ROOT_DIR}/build-linux/_deps/litehtml-src/src/el_svg.cpp")
    set(FETCHCONTENT_SOURCE_DIR_LITEHTML "${ROOT_DIR}/build-linux/_deps/litehtml-src" CACHE PATH "" FORCE)
endif()
FetchContent_Declare(
    litehtml
    GIT_REPOSITORY https://github.com/litehtml/litehtml.git
    GIT_TAG        13a32c7e366eb5cabf024e831be34b4047003777
)
FetchContent_MakeAvailable(litehtml)
if(TARGET litehtml)
    target_compile_options(litehtml PRIVATE -w)
endif()
if(TARGET gumbo)
    target_compile_options(gumbo PRIVATE -w)
endif()

# =========================================================================
# QuickJS-ng v0.8.0 (MIT embedded ES2023 JavaScript engine)
# =========================================================================
if(EXISTS "${ROOT_DIR}/.deps/quickjs/quickjs.c")
    set(QUICKJS_SRC_DIR "${ROOT_DIR}/.deps/quickjs")
elseif(EXISTS "${ROOT_DIR}/build-linux/_deps/quickjs_src-src/quickjs.c")
    set(QUICKJS_SRC_DIR "${ROOT_DIR}/build-linux/_deps/quickjs_src-src")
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

add_library(qjs_wasm STATIC
    "${QUICKJS_SRC_DIR}/cutils.c"
    "${QUICKJS_SRC_DIR}/libbf.c"
    "${QUICKJS_SRC_DIR}/libregexp.c"
    "${QUICKJS_SRC_DIR}/libunicode.c"
    "${QUICKJS_SRC_DIR}/quickjs.c"
)
target_include_directories(qjs_wasm PUBLIC "${QUICKJS_SRC_DIR}")
target_compile_definitions(qjs_wasm PRIVATE _GNU_SOURCE CONFIG_BIGNUM)
target_compile_options(qjs_wasm PRIVATE -O3 -w -funsigned-char)

# =========================================================================
# stb_image / stb_truetype (single-header image & font decoders)
# =========================================================================
if(EXISTS "${ROOT_DIR}/.deps/stb/stb_image.h")
    set(STB_INC_DIR "${ROOT_DIR}/.deps/stb")
elseif(EXISTS "${ROOT_DIR}/build-linux/_deps/stb_src-src/stb_image.h")
    set(STB_INC_DIR "${ROOT_DIR}/build-linux/_deps/stb_src-src")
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
# Single-Threaded MacWeb Engine for Browser WASM (no pthreads/COOP required!)
# =========================================================================
add_library(macweb_wasm STATIC
    "${ROOT_DIR}/browser/src/mac_toolbox_ui.cpp"
    "${ROOT_DIR}/browser/src/ui_widget_adapter.cpp"
    "${ROOT_DIR}/browser/src/http_client.cpp"
    "${ROOT_DIR}/browser/src/web_svg_math.cpp"
    "${ROOT_DIR}/browser/src/web_crypto.cpp"
    "${ROOT_DIR}/browser/src/web_css_preprocess.cpp"
    "${ROOT_DIR}/browser/src/web_engine.cpp"
)
target_include_directories(macweb_wasm PUBLIC
    "${ROOT_DIR}/browser/src"
    "${ROOT_DIR}/src"
    PRIVATE "${STB_INC_DIR}"
)
target_link_libraries(macweb_wasm PUBLIC litehtml qjs_wasm)
target_compile_definitions(macweb_wasm PUBLIC
    MACWEB_NO_THREADS=1
    MACWEB_NETWORK_MODE=3
    MACWEB_DEFAULT_PROXY_URL="http://127.0.0.1:8080"
    MACWEB_WIDGET_BACKEND=1
)
target_compile_options(macweb_wasm PRIVATE -O3 -Wall -Wextra -Wno-unused-parameter -Werror)

# =========================================================================
# Modular PowerPC Demos (optional, enabled by default for instant web demos)
# =========================================================================
option(CLASSICMAC_WITH_PPC_DEMOS "Include modular PowerPC showcase & arcade demos in WASM" ON)
if(CLASSICMAC_WITH_PPC_DEMOS)
    add_library(classicmac_ppc_apps_wasm STATIC
        "${ROOT_DIR}/apps/ppc_demos/ppc_demo_common.cpp"
        "${ROOT_DIR}/apps/ppc_demos/ppc_demo_apps.cpp"
        "${ROOT_DIR}/apps/ppc_demos/ppc_demos_apps.cpp"
        "${ROOT_DIR}/apps/ppc_demos/ppc_demos_graphics.cpp"
        "${ROOT_DIR}/apps/ppc_demos/ppc_demos_arcade.cpp"
    )
    target_include_directories(classicmac_ppc_apps_wasm PUBLIC
        "${ROOT_DIR}/apps/ppc_demos"
        "${ROOT_DIR}/src"
        "${ROOT_DIR}/browser/src"
    )
    target_compile_definitions(classicmac_ppc_apps_wasm PRIVATE MACWEB_NO_THREADS=1)
    target_compile_options(classicmac_ppc_apps_wasm PRIVATE -O3 -Wall -Wextra -Wno-unused-parameter -Werror)
endif()

# =========================================================================
# ClassicMac Core + WebAssembly C ABI Bridge (Zero SDL2 / OpenGL / ImGui!)
# =========================================================================
add_executable(classicmac_wasm
    "${CMAKE_CURRENT_SOURCE_DIR}/wasm_bridge.cpp"
    "${ROOT_DIR}/src/memory.cpp"
    "${ROOT_DIR}/src/m68k.cpp"
    "${ROOT_DIR}/src/ppc.cpp"
    "${ROOT_DIR}/src/pef_loader.cpp"
    "${ROOT_DIR}/src/ppc_toolbox.cpp"
    "${ROOT_DIR}/src/fonts.cpp"
    "${ROOT_DIR}/src/quickdraw.cpp"
    "${ROOT_DIR}/src/color_qd.cpp"
    "${ROOT_DIR}/src/pict_decoder.cpp"
    "${ROOT_DIR}/src/sane_fp.cpp"
    "${ROOT_DIR}/src/mac_vfs.cpp"
    "${ROOT_DIR}/src/resource_mgr.cpp"
    "${ROOT_DIR}/src/archive_extractor.cpp"
    "${ROOT_DIR}/src/emulator_config.cpp"
    "${ROOT_DIR}/src/host_volume.cpp"
    "${ROOT_DIR}/src/disk_loader.cpp"
    "${ROOT_DIR}/src/toolbox.cpp"
    "${ROOT_DIR}/src/m68k_asm.cpp"
    "${ROOT_DIR}/src/mac_desktop.cpp"
    "${ROOT_DIR}/src/desktop_wallpapers.cpp"
    "${ROOT_DIR}/src/desktop_control_panels.cpp"
    "${ROOT_DIR}/src/desktop_accessories.cpp"
    "${ROOT_DIR}/src/mac_audio.cpp"
)
target_include_directories(classicmac_wasm PRIVATE
    "${ROOT_DIR}/src"
    "${ROOT_DIR}/browser/src"
    "${STB_INC_DIR}"
)
target_link_libraries(classicmac_wasm PRIVATE macweb_wasm)
target_compile_definitions(classicmac_wasm PRIVATE
    MACWEB_NO_THREADS=1
    PPC_FORCE_SWITCH_LOOP=1
    M68K_FORCE_SWITCH_LOOP=1
)
if(CLASSICMAC_WITH_PPC_DEMOS)
    target_include_directories(classicmac_wasm PRIVATE "${ROOT_DIR}/apps/ppc_demos")
    target_link_libraries(classicmac_wasm PRIVATE classicmac_ppc_apps_wasm)
    target_compile_definitions(classicmac_wasm PRIVATE CLASSICMAC_WITH_PPC_DEMOS=1)
endif()
target_compile_options(classicmac_wasm PRIVATE -O3 -Wall -Wextra -Wno-unused-parameter -Werror)

set_target_properties(classicmac_wasm PROPERTIES
    OUTPUT_NAME "classicmac"
    SUFFIX ".js"
    RUNTIME_OUTPUT_DIRECTORY "${WASM_DIST_DIR}"
)

target_link_options(classicmac_wasm PRIVATE
    "-O3"
    "-sMODULARIZE=1"
    "-sEXPORT_NAME=createClassicMacModule"
    "-sENVIRONMENT=web,node"
    "-sALLOW_MEMORY_GROWTH=1"
    "-sINITIAL_MEMORY=134217728"
    "-sMAXIMUM_MEMORY=536870912"
    "-sSTACK_SIZE=4194304"
    "-sFORCE_FILESYSTEM=1"
    "-lidbfs.js"
    "-sEXPORTED_FUNCTIONS=['_malloc','_free']"
    "-sEXPORTED_RUNTIME_METHODS=['FS','IDBFS','HEAPU8','HEAPF32','UTF8ToString','stringToUTF8','lengthBytesUTF8']"
)

# Always sync static web shell + Classic Mac wallpapers + Iron Crusade 40K PPC bundle into dist/
add_custom_target(classicmac_wasm_assets ALL
    DEPENDS classicmac_wasm
    COMMAND ${CMAKE_COMMAND} -E make_directory "${WASM_DIST_DIR}/wallpapers"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${WASM_DIST_DIR}/mac_apps"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/index.html" "${WASM_DIST_DIR}/index.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/style.css"  "${WASM_DIST_DIR}/style.css"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/app.js"     "${WASM_DIST_DIR}/app.js"
    COMMENT "Staging ClassicMac WebAssembly static bundle in ${WASM_DIST_DIR}"
)

if(EXISTS "${ROOT_DIR}/wallpapers")
    add_custom_command(TARGET classicmac_wasm_assets POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${ROOT_DIR}/wallpapers" "${WASM_DIST_DIR}/wallpapers"
    )
endif()

if(EXISTS "${ROOT_DIR}/apps/iron_crusade/dist/IronCrusade_40K.pef")
    add_custom_command(TARGET classicmac_wasm_assets POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ROOT_DIR}/apps/iron_crusade/dist/IronCrusade_40K.pef"
            "${WASM_DIST_DIR}/mac_apps/IronCrusade_40K.pef"
    )
endif()
