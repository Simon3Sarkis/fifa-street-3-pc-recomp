# fifastreet3 - ReXGlue Recompiled Project
#
# SDK boilerplate lives in generated/rexglue.cmake.

cmake_minimum_required(VERSION 3.25)
project(fifastreet3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Default to the SDK submodule; pass -DREXSDK_DIR=... to use another checkout.
if(NOT REXSDK_DIR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/rexglue-sdk/CMakeLists.txt")
    set(REXSDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/rexglue-sdk" CACHE PATH "Path to rexglue-sdk source tree")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/generated/rexglue.cmake")
    include(generated/rexglue.cmake)
else()
    # Fresh clone: codegen hasn't run yet. Configure only the SDK so the
    # `rexglue` tool can be built; reconfigure after `rexglue codegen`.
    if(NOT REXSDK_DIR)
        message(FATAL_ERROR "generated/rexglue.cmake is missing and REXSDK_DIR is not set. "
            "Initialize the SDK submodule (git submodule update --init --recursive) "
            "or pass -DREXSDK_DIR=<path to rexglue-sdk>.")
    endif()
    add_subdirectory("${REXSDK_DIR}" rexglue-sdk)
    message(STATUS "generated/rexglue.cmake not found: configured the SDK only. "
        "Build the rexglue target, run codegen, then reconfigure.")
    return()
endif()

# Sources
set(FS3_SOURCES
    src/main.cpp
    src/fifastreet3_button_art.cpp
    src/fifastreet3_display.cpp
    src/fifastreet3_hooks.cpp
    src/fifastreet3_install.cpp
    src/fifastreet3_launcher.cpp
    src/fifastreet3_menu_compiler.cpp
    src/fifastreet3_menu_data.cpp
    src/fifastreet3_menu_script.cpp
    src/fifastreet3_mouse.cpp
    src/fifastreet3_options.cpp
    src/fifastreet3_pc_settings.cpp
    src/fifastreet3_shader_prep.cpp
    src/fifastreet3_translate.cpp
    src/fifastreet3_update.cpp
)

# Exe/window icon. The icon is the game's cover art, so it is not committed:
# drop your own src/fifastreet3.ico in place to embed it.
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/src/fifastreet3.ico")
    enable_language(RC)
    list(APPEND FS3_SOURCES src/fifastreet3.rc)
endif()

if(WIN32)
    add_executable(fifastreet3 WIN32 ${FS3_SOURCES})
else()
    add_executable(fifastreet3 ${FS3_SOURCES})
endif()

# Since SDK 0.10 the Xenos GPU emulation is a runtime-loaded plugin; this stages
# rexgpu-xenos next to the exe (the runtime config selects it via gpu_plugin).
rexglue_setup_target(fifastreet3 GPU_PLUGINS xenos)
if(WIN32)
    target_link_libraries(fifastreet3 PRIVATE winhttp bcrypt dbghelp)  # updater; dbghelp: debug watch
endif()
# xxHash (header only, inlined) for the shader preparation's checks.
target_include_directories(fifastreet3 PRIVATE third_party/rexglue-sdk/thirdparty/xxHash)
# The menus' display face (Anton, SIL OFL 1.1: packaging/fonts/OFL.txt) next to the exe, as in a
# release.
add_custom_command(TARGET fifastreet3 POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:fifastreet3>/fonts
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/packaging/fonts/Anton-Regular.ttf
        $<TARGET_FILE_DIR:fifastreet3>/fonts/Anton-Regular.ttf
    VERBATIM)

# The SDK writes librexruntime into its own out/<platform> folder, but the host
# only looks next to itself (@loader_path / $ORIGIN). Windows stages it via
# TARGET_RUNTIME_DLLS in the SDK; do the same here for macOS and Linux.
if(NOT WIN32 AND TARGET rexruntime)
    add_custom_command(TARGET fifastreet3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:rexruntime> $<TARGET_FILE_DIR:fifastreet3>
        VERBATIM
    )
endif()
