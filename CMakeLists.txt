cmake_minimum_required(VERSION 3.25)
project(KEYRecomp LANGUAGES CXX)
include(CTest)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# Use only the guest headers. The host supplies the FIFO entry points.
add_library(wiicompiled_abi INTERFACE)
target_include_directories(wiicompiled_abi SYSTEM INTERFACE third_party/wiicompiled/runtime/include)

add_subdirectory(gx)
add_subdirectory(runtime)
