// SPDX-License-Identifier: GPL-3.0-only
#include "../../game/osd/overlay.h"
#include "../../game/ui/renderer.h"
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

void PhysicalOutput(HWND window) {
    using namespace key::gx;
    Check(AreDpiAwarenessContextsEqual(GetWindowDpiAwarenessContext(window),
                                       DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2),
          "Game window lacks per-monitor DPI awareness");
    D3D11Renderer renderer(640, 480, Adapter::Warp, {5, 1, false});
    renderer.Present();
    Check(renderer.Stats().presentations == 0, "Headless flush counted as a presentation");
    renderer.AttachWindow(window, false);
    uint64_t presented = 0;
    renderer.Clear({0, 0, 0, 1});
    for (const auto width : {3840, 960}) {
        const auto height = width * 9 / 16;
        Check(SetWindowPos(window, nullptr, 0, 0, width, height, SWP_NOACTIVATE | SWP_NOZORDER), "Resize window");
        renderer.Present();
        Check(renderer.Stats().presentations == ++presented, "Window presentation count");
        const auto info = renderer.Presentation();
        Check(info.inputWidth == 3200 && info.inputHeight == 2400, "5x EFB changed with window size");
        Check(info.outputWidth == width && info.outputHeight == height, "Output differs from physical client size");
    }
}

void Config(const fs::path& file) {
    Check(LoadSettings(file) == Settings{.chinese = false} && !fs::exists(file), "Missing file defaults to English");
    std::ofstream(file) << R"({"version":1,"fullscreen":true})";
    Check(LoadSettings(file) == Settings{.chinese = false, .showFps = false, .fullscreen = true}, "Legacy defaults");
    std::ofstream(file) << R"({"language":"en"})";
    Check(!LoadSettings(file).chinese, "Explicit English preference");
    std::ofstream(file) << R"({"language":"zh-CN"})";
    Check(LoadSettings(file).chinese, "Explicit Chinese preference");
    Settings s{.volume = 34, .chinese = true, .fullscreen = true, .quality = {8, 4, true}};
    s.dlss = key::gx::DlssMode::Performance;
    s.geometryMotion = true;
    s.showFps = true;
    s.ultrawide = true;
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
                                R"({"show_fps":1})", R"({"resolution_scale":7})", R"({"resolution_scale":2.5})",
                                R"({"msaa_samples":2})", R"({"msaa_samples":8})", R"({"fxaa":1})", R"({"fsr1":1})",
                                R"({"ultrawide":1})", R"({"dlss_mode":"fast"})", R"({"dlss_mode":1})",
                                R"({"geometry_motion":1})",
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

void FullscreenShortcut(const fs::path& file, HWND window) {
    Settings active;
    active.ultrawide = true; // Session override.
    GamepadInput input;
    ImGuiRenderer ui;
    Overlay menu(input, active, {}, file, false);
    constexpr LPARAM alt = 1u << 29, repeat = 1u << 30;
    const auto key = [&](unsigned vk) {
        menu.Message(window, WM_KEYDOWN, vk, 0);
        menu.Message(window, WM_KEYUP, vk, 0);
        menu.Tick();
    };
    const auto toggle = [&] {
        Check(menu.Message(window, WM_SYSKEYDOWN, VK_RETURN, alt), "Alt+Enter not consumed");
        Check(menu.Message(window, WM_SYSCHAR, VK_RETURN, alt), "Alt+Enter system character leaked");
        Check(menu.Message(window, WM_SYSKEYDOWN, VK_RETURN, alt | repeat), "Alt+Enter repeat leaked");
        Check(menu.Message(window, WM_KEYDOWN, VK_RETURN, repeat), "Enter leaked after releasing Alt");
        Check(menu.Message(window, WM_KEYUP, VK_RETURN, 0), "Shortcut key-up leaked");
        menu.Tick();
    };
    Check(!menu.Message(window, WM_KEYDOWN, VK_RETURN, 0), "Game Enter consumed");
    menu.Message(window, WM_KEYUP, VK_RETURN, 0);
    toggle();
    Check(active.fullscreen && LoadSettings(file) == Settings{.fullscreen = true}, "Fullscreen shortcut save");
    key(VK_F10);
    key(VK_LEFT);
    toggle();
    Check(menu.Visible() && !active.fullscreen && menu.Volume() == 99 && LoadSettings(file) == Settings{},
          "Shortcut applied other edits or closed the menu");
    key('S');
    Check(active.volume == 99 && !active.fullscreen && !LoadSettings(file).fullscreen, "Stale fullscreen draft");
    key('E');
    key(VK_RETURN);
    key('S');
    Check(active.fullscreen && LoadSettings(file).fullscreen, "Menu did not restore fullscreen");
    toggle();
    key('D');
    Check(!active.fullscreen && !LoadSettings(file).fullscreen, "Discard undid shortcut");
    menu.Message(window, WM_KILLFOCUS, 0, 0);
    toggle();
    Check(!active.fullscreen, "Unfocused shortcut");
    menu.Message(window, WM_SETFOCUS, 0, 0);
    SaveSettings(file, Settings{.volume = 13});
    toggle();
    Check(active.fullscreen && LoadSettings(file) == Settings{.volume = 13}, "Shortcut overwrote external edits");
    SaveSettings(file, {});
}

void Reconstruction(const fs::path& file, HWND window) {
    using namespace key::gx;
    Settings saved{.fsr1=true,.quality={2,1,true}};
    SaveSettings(file,saved);
    Settings active = saved;
    active.dlss = DlssMode::Dlaa; // Command-line overrides.
    active.geometryMotion = true;
    active.ultrawide = true;
    GamepadInput input;
    ImGuiRenderer ui;
    Overlay menu(input,active,saved,file,false);
    D3D11Renderer renderer(64,48,Adapter::Warp,{2,1,true});
    renderer.AttachWindow(window,false);
    renderer.Clear({0,0,0,1});
    renderer.SetOverlay([&](auto* context, unsigned w, unsigned h) {
        ui.Begin(context, w, h);
        menu.Draw(renderer.Presentation());
        ui.End();
    });
    const auto key = [&](unsigned code) {
        menu.Message(window,WM_KEYDOWN,code,0);
        menu.Message(window,WM_KEYUP,code,0);
        menu.Tick();
        renderer.SetFsr1(menu.Fsr1Enabled());
        Check(!renderer.SetDlss(menu.Dlss(),menu.GeometryMotion()), "WARP enabled geometry");
        renderer.Present();
    };
    key(VK_F10);
    key(VK_LEFT);
    key('S');
    Check(!LoadSettings(file).ultrawide && active.ultrawide, "Ultrawide session override leaked to disk");
    Check(LoadSettings(file).dlss == DlssMode::Off && !LoadSettings(file).geometryMotion,
          "NVIDIA session override leaked to disk");
    key('E');
    for (int i = 0; i < 4; ++i) key(VK_DOWN);
    key(VK_RIGHT);
    Check(menu.Dlss() == DlssMode::Off, "DLAA wrap");
    key(VK_DOWN);
    key(VK_LEFT);
    Check(menu.GeometryMotion(), "Geometry changed while NVIDIA off");
    key(VK_UP);
    for (auto mode : {DlssMode::Quality,DlssMode::Balanced,DlssMode::Performance}) {
        key(VK_RIGHT);
        const auto info = renderer.Presentation();
        Check(menu.Dlss() == mode && active.dlss == DlssMode::Dlaa && info.status == DlssStatus::Unavailable &&
              info.fsr1 && info.fxaa && !info.geometry, "Mode preview or fallback");
    }
    key(VK_DOWN);
    key(VK_RETURN);
    key('D');
    Check(menu.Dlss() == DlssMode::Dlaa && menu.GeometryMotion(), "Discard NVIDIA preview");
    key(VK_F10);
    key('E');
    for (int i = 0; i < 4; ++i) key(VK_DOWN);
    key(VK_LEFT);
    key(VK_LEFT);
    key(VK_DOWN);
    key(VK_RETURN);
    key(VK_ESCAPE);
    auto disk = LoadSettings(file);
    Check(active.dlss == DlssMode::Balanced && disk.dlss == active.dlss && !disk.geometryMotion &&
          !active.geometryMotion && disk.fsr1 && disk.quality.fxaa, "NVIDIA save or fallback preferences");
    renderer.SetOverlay({});
    SaveSettings(file,{});
}

void Menu(const fs::path& file, HWND window) {
    Settings active;
    active.motion.invertX = true; // Session override.
    GamepadInput input;
    ImGuiRenderer ui;
    Overlay menu(input, active, {}, file, false);
    key::gx::D3D11Renderer renderer(64, 48, key::gx::Adapter::Warp, {2, 4, true});
    renderer.AttachWindow(window, false);
    renderer.Clear({.4f, .2f, .1f, 1});
    const auto before = renderer.ReadRgba8();
    int frames = 0;
    renderer.SetOverlay([&](auto* context, unsigned w, unsigned h) {
        Check(w == 960 && h == 540, "Unexpected overlay dimensions");
        ui.Begin(context, w, h);
        menu.Draw(renderer.Presentation());
        ui.End();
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
    key(VK_DOWN);
    key(VK_RETURN);
    Check(!active.showFps, "FPS changed before save");
    key('E');
    key(VK_RETURN);
    key(VK_DOWN);
    for (int i = 0; i < 7; ++i) key(VK_RIGHT);
    key(VK_DOWN);
    key(VK_LEFT);
    key(VK_DOWN);
    key(VK_RETURN);
    Check(menu.Fsr1Enabled() && !active.fsr1, "FSR 1 preview");
    for (int i = 0; i < 3; ++i) key(VK_DOWN);
    key(VK_RETURN);
    Check(!active.ultrawide, "Ultrawide changed before save");
    Check(active.quality == key::gx::RenderQuality{}, "Unsaved graphics applied");
    key('E');
    key(VK_RIGHT);
    key(VK_RETURN);
    key(VK_DOWN); // Conflict with Move down.
    key(VK_RETURN);
    key('S');
    Check(active.fsr1 && LoadSettings(file).fsr1, "FSR 1 save");
    Check(active.showFps && LoadSettings(file).showFps, "FPS save");
    Check(active.ultrawide && LoadSettings(file).ultrawide, "Ultrawide save");
    Check(active.quality == key::gx::RenderQuality{8, 4, true} && LoadSettings(file).quality == active.quality,
          "Resolution limit, AA wrap or save");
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
    key(VK_DOWN);
    key(VK_DOWN);
    key(VK_LEFT);
    key('E');
    key(VK_DOWN);
    key(VK_LEFT);
    key(VK_DOWN);
    key(VK_DOWN);
    key(VK_RIGHT);
    Check(!menu.Fsr1Enabled(), "FSR 1 off preview");
    click(210, 502);
    frame(); // Wait for all menu inputs to be released.
    Check(!menu.Visible() && menu.Volume() == 99 && LoadSettings(file).volume == 99, "Discard");
    Check(LoadSettings(file).quality.scale == 8 && active.quality.scale == 8, "Discard graphics");
    Check(menu.Fsr1Enabled() && LoadSettings(file).fsr1, "Discard FSR 1");
    Check(active.showFps && LoadSettings(file).showFps, "Discard FPS");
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
    ImGuiRenderer ui;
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
    tap(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    tap(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    tap(SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    tap(SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    tap(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    tap(SDL_GAMEPAD_BUTTON_SOUTH);
    Check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY, -32768), "Virtual stick");
    menu.Tick();
    Check(SDL_SetJoystickVirtualAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY, 0), "Center stick");
    menu.Tick();
    tap(SDL_GAMEPAD_BUTTON_EAST);
    Check(!menu.Visible() && LoadSettings(file).controls.pad[0] == RightYMinus, "Capture signed stick");
    Check(LoadSettings(file).quality == key::gx::RenderQuality{2, 1, true}, "Gamepad graphics controls");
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
        PhysicalOutput(window);
        Config(file);
        FullscreenShortcut(file, window);
        Reconstruction(file,window);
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
