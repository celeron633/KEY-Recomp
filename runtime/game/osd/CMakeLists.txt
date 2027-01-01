include(FetchContent)
FetchContent_Declare(nlohmann_json
    URL https://codeload.github.com/nlohmann/json/tar.gz/refs/tags/v3.12.0
    URL_HASH SHA256=4b92eb0c06d10683f7447ce9406cb97cd4b453be18d7279320f7b2f025c10187)
FetchContent_MakeAvailable(nlohmann_json)

add_library(osd STATIC settings.cpp overlay.cpp layout.cpp)
target_link_libraries(osd PUBLIC gamepad PRIVATE imgui_dx11 nlohmann_json::nlohmann_json)
if(KEY_TEST_GAMEPAD)
    add_executable(runtime_osd_test ../../tests/input/osd_test.cpp)
    target_compile_definitions(runtime_osd_test PRIVATE _WIN32_WINNT=0x0A00)
    target_link_libraries(runtime_osd_test PRIVATE key_window_resources osd imgui_dx11)
    add_test(NAME runtime.osd COMMAND runtime_osd_test)
endif()
