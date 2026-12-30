add_library(runtime STATIC src/cpu.cpp src/ppc_helpers.cpp src/ppc_quantized.cpp src/crash_report.cpp
    src/memory.cpp src/boot_memory.cpp src/gx_fifo.cpp src/gx_bridge.cpp src/gx_capture.cpp src/pos_matrix.cpp
    src/boot/clock.cpp src/rk5e01/stage.cpp src/rk5e01/engine_trace.cpp src/rk5e01/ultrawide.cpp
    src/devices/audio_dma.cpp src/devices/ax_mailbox.cpp src/devices/ax_mixer.cpp
    src/devices/ax_voice.cpp src/devices/dsp.cpp src/devices/interrupts.cpp
    src/devices/ipl.cpp src/devices/video_si.cpp src/devices/wpad.cpp src/services/disc.cpp src/services/es_metadata.cpp
    src/services/ios_service.cpp src/services/nand.cpp src/input/motion.cpp)
target_include_directories(runtime PUBLIC include)
target_compile_features(runtime PUBLIC cxx_std_20)
target_link_libraries(runtime PUBLIC gx wiicompiled_abi)
if(KEY_FASTMEM)
    target_sources(runtime PRIVATE src/fastmem.cpp)
endif()

if(BUILD_TESTING)
    add_executable(runtime_mem1_bench EXCLUDE_FROM_ALL tests/mem1_bench.cpp)
    target_link_libraries(runtime_mem1_bench PRIVATE runtime)
    add_executable(runtime_copy_bench EXCLUDE_FROM_ALL tests/copy_bench.cpp)
    target_link_libraries(runtime_copy_bench PRIVATE runtime)

    add_executable(runtime_cpu_test tests/cpu_test.cpp)
    target_link_libraries(runtime_cpu_test PRIVATE runtime)
    add_test(NAME runtime.cpu COMMAND runtime_cpu_test)
    set_tests_properties(runtime.cpu PROPERTIES PASS_REGULAR_EXPRESSION "Wii memory backend: ${KEY_MEMORY_BACKEND}")

    add_executable(runtime_crash_report_test tests/crash_report_test.cpp)
    target_link_libraries(runtime_crash_report_test PRIVATE runtime)
    add_test(NAME runtime.crash_report COMMAND runtime_crash_report_test)

    add_executable(runtime_boot_memory_test tests/boot_memory_test.cpp)
    target_link_libraries(runtime_boot_memory_test PRIVATE runtime)
    add_test(NAME runtime.boot_memory COMMAND runtime_boot_memory_test)

    add_executable(runtime_fifo_test tests/gx_fifo_test.cpp native/render.cpp)
    target_link_libraries(runtime_fifo_test PRIVATE runtime)
    add_test(NAME runtime.fifo COMMAND runtime_fifo_test)

    add_executable(runtime_capture_test tests/gx_capture_test.cpp)
    target_link_libraries(runtime_capture_test PRIVATE runtime)
    add_test(NAME runtime.capture COMMAND runtime_capture_test)

    foreach(test IN ITEMS boot/clock rk5e01/stage devices/audio_dma devices/ax_mailbox devices/ax_mixer devices/ave_gpio devices/dsp_boot devices/wpad
            devices/exi_dma devices/interrupts devices/ipl devices/video_si input/motion
            services/disc services/es_metadata services/ios_nand services/ios_service services/nand)
        get_filename_component(name "${test}" NAME)
        add_executable(runtime_${name}_test tests/${test}_test.cpp)
        target_link_libraries(runtime_${name}_test PRIVATE runtime)
        add_test(NAME runtime.${name} COMMAND runtime_${name}_test)
    endforeach()
    target_sources(runtime_stage_test PRIVATE native/scene.cpp)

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
