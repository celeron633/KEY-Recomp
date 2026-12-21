cmake_minimum_required(VERSION 3.25)
project(KEYRecomp LANGUAGES CXX)
if(NOT MINGW OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "Clang" OR
   NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|X86_64)$")
    message(FATAL_ERROR "Use the Windows x64 LLVM-MinGW toolchain (see docs/build/README.md)")
endif()
include(CTest)
add_link_options(-static)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# The host supplies dispatch, checked guest memory and device access.
add_library(wiicompiled_abi INTERFACE)
target_include_directories(wiicompiled_abi SYSTEM INTERFACE third_party/wiicompiled/runtime/include)
target_compile_definitions(wiicompiled_abi INTERFACE WIICOMPILED_CHECKED_HOST=1)
# PSQ and stack FPR inlines use SSSE3 shuffles and SSE4.1 widening.
target_compile_options(wiicompiled_abi INTERFACE -mssse3 -msse4.1 -fno-fast-math -ffp-contract=off)

add_subdirectory(gx)
add_subdirectory(runtime)
add_subdirectory(tools/gx_audit)

option(KEY_BUILD_GAME "Build the local RK5E01 executable" OFF)
option(KEY_TEST_GAMEPAD "Build the SDL virtual gamepad and OSD tests" OFF)
if(KEY_BUILD_GAME OR KEY_TEST_GAMEPAD)
    enable_language(C)
    add_subdirectory(runtime/game/input)
    add_subdirectory(runtime/game/osd)
endif()
if(KEY_BUILD_GAME)
    add_subdirectory(runtime/game)
endif()
