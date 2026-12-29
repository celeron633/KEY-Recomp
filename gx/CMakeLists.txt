cmake_minimum_required(VERSION 3.24)
project(gx LANGUAGES CXX)
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "gx targets Windows x64")
endif()
if(PROJECT_IS_TOP_LEVEL)
    include(CTest)
endif()
add_library(gx STATIC
    src/fifo/gx_stream.cpp
    src/fifo/command_processor.cpp
    src/display/display.cpp
    src/display/draw.cpp
    src/display/tev.cpp
    src/display/texture.cpp
    src/display/xfb.cpp
    src/dx11/d3d11_renderer.cpp
    src/dx11/pipeline.cpp
    src/dx11/efb.cpp
    src/dx11/dlss.cpp
    src/dx11/present.cpp)
target_link_libraries(gx PRIVATE d3d11 dxgi d3dcompiler)
target_compile_definitions(gx PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_features(gx PUBLIC cxx_std_20)
target_include_directories(gx PUBLIC include)

set(GX_STREAMLINE_SDK "$ENV{GX_STREAMLINE_SDK}" CACHE PATH "Optional NVIDIA Streamline 2.14.16 SDK for DLSS SR")
if(GX_STREAMLINE_SDK)
    set_source_files_properties(src/dx11/dlss.cpp PROPERTIES
        COMPILE_DEFINITIONS "GX_STREAMLINE;_WIN32_WINNT=0x0A00")
    target_include_directories(gx SYSTEM PRIVATE "${GX_STREAMLINE_SDK}/include")
    foreach(file IN ITEMS sl.interposer.dll sl.common.dll sl.dlss.dll nvngx_dlss.dll nvngx_dlss.license.txt)
        configure_file("${GX_STREAMLINE_SDK}/bin/x64/${file}" "${CMAKE_BINARY_DIR}/dlss/${file}" COPYONLY)
    endforeach()
    configure_file("${GX_STREAMLINE_SDK}/license.txt" "${CMAKE_BINARY_DIR}/dlss/streamline.license.txt" COPYONLY)
endif()

# Embed the upstream HLSL so standalone builds and the game need no shader files at runtime.
set(fsr1_dir "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/fsr1")
foreach(header IN ITEMS ffx_a ffx_fsr1)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${fsr1_dir}/${header}.h")
    file(READ "${fsr1_dir}/${header}.h" ${header})
endforeach()
configure_file(src/dx11/fsr1_shader.h.in fsr1_shader.h @ONLY)
target_include_directories(gx PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

if(BUILD_TESTING)
    foreach(name IN ITEMS stream xfb command_processor display effects quality)
        add_executable(gx_${name}_test tests/${name}_test.cpp)
        target_link_libraries(gx_${name}_test PRIVATE gx)
        add_test(NAME gx.${name} COMMAND gx_${name}_test)
    endforeach()
endif()
