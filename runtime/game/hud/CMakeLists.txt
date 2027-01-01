add_library(hud STATIC fps.cpp)
target_compile_features(hud PUBLIC cxx_std_20)
target_link_libraries(hud PRIVATE imgui_dx11)

if(KEY_TEST_GAMEPAD)
    add_executable(runtime_fps_test ../../tests/hud/fps_test.cpp)
    target_link_libraries(runtime_fps_test PRIVATE key_window_resources gx hud imgui_dx11)
    add_test(NAME runtime.fps COMMAND runtime_fps_test)
endif()
