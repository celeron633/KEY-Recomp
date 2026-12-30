set(gen "${PROJECT_SOURCE_DIR}/generated")
include(translate.cmake)
include("${gen}/build_shards/shards.cmake")
if(NOT MKW_BASE_FUNCTION_COUNT EQUAL 32699)
    message(FATAL_ERROR "Regenerate RK5E01 with runtime/native before building")
endif()
add_library(rk5_translated OBJECT ${MKW_BASE_COMMON_SHARDS} ${MKW_BASE_PORTABLE_SENSITIVE_SHARDS}
    ${MKW_BASE_REGISTRATION_SOURCES} "${gen}/guest_symbol_table.cpp"
    "${gen}/functions/func_80647640.cpp" "${gen}/functions/func_80684770.cpp"
    "${gen}/functions/func_8068BD70.cpp" "${gen}/functions/func_80057C88.cpp"
    "${gen}/functions/func_8009D644.cpp" "${gen}/functions/func_8065D3A0.cpp"
    "${gen}/functions/func_800217B8.cpp" "${gen}/functions/func_8002F130.cpp"
    "${gen}/functions/func_807709A0.cpp" "${gen}/functions/func_800548AC.cpp"
    "${gen}/functions/func_80054880.cpp" "${gen}/functions/func_802BB0B4.cpp"
    "${gen}/functions/func_80021810.cpp" "${gen}/functions/func_80647C40.cpp")
target_link_libraries(rk5_translated PRIVATE runtime)
target_precompile_headers(rk5_translated PRIVATE <guest_abi/guest_abi_pch.h>)
target_compile_options(rk5_translated PRIVATE -g0 -Wno-parentheses-equality)

enable_language(RC)
set_source_files_properties(key_recomp.rc PROPERTIES
    INCLUDE_DIRECTORIES "${PROJECT_SOURCE_DIR}/assets"
    OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/assets/KEY.ico")
add_executable(key_recomp main.cpp window.cpp audio_output.cpp key_recomp.rc
    ../native/render.cpp ../native/main.cpp ../native/scene.cpp ../native/pos_matrix.cpp ../native/services/ios.cpp
    ../native/devices/wpad.cpp
    ../native/threading/scheduler.cpp ../native/devices/dsp.cpp ../src/threading/continuations.cpp)
target_include_directories(key_recomp PRIVATE ../native)
target_compile_definitions(key_recomp PRIVATE _WIN32_WINNT=0x0A00)
target_link_libraries(key_recomp PRIVATE runtime osd rk5_translated gx_audit_core bcrypt xaudio2_9 ole32)
target_link_options(key_recomp PRIVATE -Wl,--stack,16777216)
