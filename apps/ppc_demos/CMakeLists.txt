# Modular PowerPC Applications & Showcases (extracted out of src/ppc_toolbox.cpp)
# Owned by ppc-qd-perf-eng — add modular app source files here cleanly.
add_library(classicmac_ppc_apps STATIC
    ppc_demo_common.cpp
    ppc_demo_apps.cpp
    ppc_demos_apps.cpp
    ppc_demos_graphics.cpp
    ppc_demos_arcade.cpp
)
target_include_directories(classicmac_ppc_apps PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${CMAKE_SOURCE_DIR}/src"
    "${CMAKE_SOURCE_DIR}/browser/src"
)
target_link_libraries(classicmac_ppc_apps PRIVATE litehtml qjs)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(classicmac_ppc_apps PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
if(WIN32)
    target_compile_definitions(classicmac_ppc_apps PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN SDL_MAIN_HANDLED)
else()
    target_compile_definitions(classicmac_ppc_apps PUBLIC SDL_MAIN_HANDLED)
endif()
