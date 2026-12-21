// SPDX-License-Identifier: GPL-3.0-only
#include "../../game/osd/overlay.h"
#include <SDL3/SDL_hints.h>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace key::runtime;
namespace fs = std::filesystem;
void Check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

void Config(const fs::path& file) {
    Check(LoadSettings(file) == Settings{} && !fs::exists(file), "Missing file defaults");
    Settings s{.volume = 34, .chinese = true, .fullscreen = true};
    s.controls.keys[4] = 'J';
    s.controls.pad[5] = RightTrigger;
    s.motion = {.tilt = TiltSource::Triggers,
                .pointer = PointerSource::Gyro,
                .tiltGain = 3,
                .stickDeadzone = .9f,
                .gyroDeadzone = .1f,
                .invertY = true,
                .keyboard = false};
    s.calibration = {"abcd0123456789abcdef0123456789ab", {.02f, .01f, -.03f}};
    SaveSettings(file, s);
    Check(LoadSettings(file) == s, "JSON round trip");
    auto duplicate = s;
    duplicate.controls.keys[0] = 'J';
    bool rejected = false;
    try {
        SaveSettings(file, duplicate);
    } catch (const std::exception&) {
        rejected = true;
    }
    Check(rejected && LoadSettings(file) == s, "Duplicate key overwrote configuration");
    for (const auto* invalid : {R"({"volume":101})", R"({"volume":true})", R"({"language":"es"})",
                                R"({"gamepad":{"up":"none"},"keyboard":{"up":0}})", R"({"motion":{"sensitivity":9}})",
                                R"({"keyboard":{"up":121}})", R"({"gamepad":{"a":"nonexistent"}})", "{"}) {
        std::ofstream(file) << invalid;
        rejected = false;
        try {
            LoadSettings(file);
        } catch (const std::exception&) {
            rejected = true;
        }
        Check(rejected, "Invalid config accepted");
    }
    SaveSettings(file, {});
}

void Menu(const fs::path& file, HWND window) {
    Settings active;
    active.motion.invertX = true; // Session override.
    GamepadInput input;
    Overlay menu(input, active, {}, file, false);
    key::gx::D3D11Renderer renderer(64, 48, key::gx::Adapter::Warp);
    renderer.AttachWindow(window, false);
    renderer.Clear({.4f, .2f, .1f, 1});
    const auto before = renderer.ReadRgba8();
    int frames = 0;
    renderer.SetOverlay([&](auto* context, auto* source, unsigned w, unsigned h) {
        Check(w == 960 && h == 540, "Unexpected overlay dimensions");
        menu.Draw(context, source, w, h);
        ++frames;
    });
    const auto frame = [&] {
        menu.Tick();
        renderer.Present();
    };
    const auto key = [&](unsigned vk) {
        Check(menu.Message(window, WM_KEYDOWN, vk, 0), "Menu did not consume key");
        menu.Message(window, WM_KEYUP, vk, 0);
        frame();
    };
    const auto click = [&](int x, int y) {
        const auto at = MAKELPARAM(x, y);
        menu.Message(window, WM_MOUSEMOVE, 0, at);
        frame();
        menu.Message(window, WM_LBUTTONDOWN, MK_LBUTTON, at);
        frame();
        menu.Message(window, WM_LBUTTONUP, 0, at);
        frame();
    };
    key(VK_INSERT);
    frame();
    key(VK_LEFT);
    Check(menu.Volume() == 99 && active.volume == 100, "Volume preview");
    key(VK_DOWN);
    key(VK_RIGHT);
    key('E');
    key(VK_RETURN);
    key('E');
    key(VK_RIGHT);
    key(VK_RETURN);
    key(VK_DOWN); // Conflict with Move down.
    key(VK_RETURN);
    key('S');
    Check(active.fullscreen && active.volume == 99 && active.controls.keys[0] == VK_DOWN &&
              active.controls.keys[1] == VK_UP && !LoadSettings(file).motion.invertX && active.motion.invertX,
          "Save, conflict swap or command-line isolation");
    if (fs::exists("C:/Windows/Fonts/msyh.ttc")) Check(active.chinese, "Chinese unavailable");
    key(VK_RETURN);
    menu.Message(window, WM_KILLFOCUS, 0, 0);
    menu.Message(window, WM_SETFOCUS, 0, 0);
    key('E');
    key(VK_DOWN);
    key(VK_RIGHT);
    key(VK_ESCAPE);
    Check(!menu.Visible() && active.motion.tilt == TiltSource::Sensor &&
              LoadSettings(file).motion.tilt == TiltSource::Sensor,
          "Capture cancellation, motion edit or close");
    key(VK_F10);
    key(VK_LEFT);
    click(210, 502);
    frame(); // Wait for all menu inputs to be released.
    Check(!menu.Visible() && menu.Volume() == 99 && LoadSettings(file).volume == 99, "Discard");
    key(VK_INSERT);
    key(VK_LEFT);
    SaveSettings(file, Settings{.volume = 13});
    key('S');
    Check(LoadSettings(file).volume == 13 && active.volume == 99, "Concurrent change was overwritten");
    renderer.SetOverlay({});
    renderer.Present();
    Check(frames >= 20 && renderer.ReadRgba8() == before, "OSD contaminated EFB");
}

void PadMenu(const fs::path& file) {
    for (auto hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_JOYSTICK_WGI,
                      SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_DIRECTINPUT})
        SDL_SetHintWithPriority(hint, "0", SDL_HINT_OVERRIDE);
    GamepadInput input;
    input.Open();
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    const auto id = SDL_AttachVirtualJoystick(&desc);
    Check(id && input.Poll().state.id == id, "Missing virtual controller");
    auto* pad = SDL_GetJoystickFromID(id);
    auto active = LoadSettings(file);
    Overlay menu(input, active, active, file, false);
    const auto button = [&](int code, bool down) {
        Check(SDL_SetJoystickVirtualButton(pad, code, down), "Virtual button");
        menu.Tick();
    };
    const auto tap = [&](int code) {
        button(code, true);
        button(code, false);
    };
    button(SDL_GAMEPAD_BUTTON_START, true);
    button(SDL_GAMEPAD_BUTTON_BACK, true);
    Check(menu.Visible(), "Back + Start");
    button(SDL_GAMEPAD_BUTTON_START, false);
    button(SDL_GAMEPAD_BUTTON_BACK, false);
    tap(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    tap(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    tap(SDL_GAMEPAD_BUTTON_SOUTH);
    Check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY, -32768), "Virtual stick");
    menu.Tick();
    Check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY, 0), "Center stick");
    menu.Tick();
    tap(SDL_GAMEPAD_BUTTON_EAST);
    Check(!menu.Visible() && LoadSettings(file).controls.pad[0] == RightYMinus, "Capture signed stick");
    Check(SDL_DetachVirtualJoystick(id), "Detach");
}
}

int main() {
    const auto file = fs::temp_directory_path() / ("key-osd-" + std::to_string(GetCurrentProcessId()) + ".json");
    const auto window =
        CreateWindowW(L"STATIC", L"OSD test", WS_POPUP, 0, 0, 960, 540, nullptr, nullptr, nullptr, nullptr);
    if (fs::exists(file)) return 1;
    int result = 0;
    try {
        Check(window, "OSD fixture");
        Config(file);
        Menu(file, window);
        PadMenu(file);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        result = 1;
    }
    if (window) DestroyWindow(window);
    fs::remove(file);
    return result;
}
