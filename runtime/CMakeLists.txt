add_library(runtime STATIC src/cpu.cpp src/ppc_helpers.cpp src/ppc_quantized.cpp
    src/memory.cpp src/boot_memory.cpp src/gx_fifo.cpp src/gx_bridge.cpp src/gx_capture.cpp)
target_include_directories(runtime PUBLIC include)
target_compile_features(runtime PUBLIC cxx_std_20)
target_link_libraries(runtime PUBLIC gx wiicompiled_abi)

if(BUILD_TESTING)
    add_executable(runtime_cpu_test tests/cpu_test.cpp)
    target_link_libraries(runtime_cpu_test PRIVATE runtime)
    add_test(NAME runtime.cpu COMMAND runtime_cpu_test)

    add_executable(runtime_boot_memory_test tests/boot_memory_test.cpp)
    target_link_libraries(runtime_boot_memory_test PRIVATE runtime)
    add_test(NAME runtime.boot_memory COMMAND runtime_boot_memory_test)

    add_executable(runtime_fifo_test tests/gx_fifo_test.cpp)
    target_link_libraries(runtime_fifo_test PRIVATE runtime)
    add_test(NAME runtime.fifo COMMAND runtime_fifo_test)

    add_executable(runtime_capture_test tests/gx_capture_test.cpp)
    target_link_libraries(runtime_capture_test PRIVATE runtime)
    add_test(NAME runtime.capture COMMAND runtime_capture_test)

    add_subdirectory(tests/translation)

    add_executable(runtime_startup_test tests/startup_test.cpp)
    target_link_libraries(runtime_startup_test PRIVATE runtime synthetic_ppc)
    add_test(NAME runtime.startup COMMAND runtime_startup_test)
    set_tests_properties(runtime.startup PROPERTIES TIMEOUT 10)

    add_executable(runtime_dx11_test tests/dx11_fifo_test.cpp)
    target_link_libraries(runtime_dx11_test PRIVATE runtime synthetic_ppc)
    add_test(NAME runtime.dx11_warp COMMAND runtime_dx11_test)
    add_test(NAME runtime.translated COMMAND runtime_dx11_test --translated)
endif()
