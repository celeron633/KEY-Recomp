include(FetchContent)
FetchContent_Declare(imgui
    URL https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.92.5
    URL_HASH SHA256=0eb50fe9aeba1a51f96b5843c7f630a32ed2e9362d693c61b87e4fa870cf826d)
FetchContent_Declare(nlohmann_json
    URL https://codeload.github.com/nlohmann/json/tar.gz/refs/tags/v3.12.0
    URL_HASH SHA256=4b92eb0c06d10683f7447ce9406cb97cd4b453be18d7279320f7b2f025c10187)
FetchContent_MakeAvailable(imgui nlohmann_json)

add_library(imgui_dx11 STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(imgui_dx11 PUBLIC ${imgui_SOURCE_DIR})
target_link_libraries(imgui_dx11 PRIVATE d3d11 d3dcompiler)

add_library(osd STATIC settings.cpp overlay.cpp layout.cpp)
target_link_libraries(osd PUBLIC gamepad PRIVATE imgui_dx11 nlohmann_json::nlohmann_json)
if(KEY_TEST_GAMEPAD)
    add_executable(runtime_osd_test ../../tests/input/osd_test.cpp)
    target_compile_definitions(runtime_osd_test PRIVATE _WIN32_WINNT=0x0A00)
    target_link_libraries(runtime_osd_test PRIVATE key_window_resources osd)
    add_test(NAME runtime.osd COMMAND runtime_osd_test)
endif()
