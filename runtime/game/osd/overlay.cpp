// SPDX-License-Identifier: GPL-3.0-only
#include "overlay.h"
#include <imgui.h>
#include <backends/imgui_impl_dx11.h>
#include <d3d11.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <iostream>

namespace key::runtime {
namespace {
constexpr uint64_t Bit(int button) { return 1ull << button; }

// Persist edited fields only. A command-line motion override is session-local.
MotionSettings Merge(MotionSettings saved, const MotionSettings& active, const MotionSettings& draft) {
    const auto field = [&](auto member) {
        if (active.*member != draft.*member) saved.*member = draft.*member;
    };
    using M = MotionSettings;
    field(&M::tilt);
    field(&M::pointer);
    field(&M::tiltGain);
    field(&M::sensitivity);
    field(&M::stickDeadzone);
    field(&M::gyroDeadzone);
    field(&M::invertTilt);
    field(&M::invertX);
    field(&M::invertY);
    field(&M::keyboard);
    return saved;
}
}

Overlay::Overlay(GamepadInput& input, Settings& current, const Settings& disk, std::filesystem::path path, bool error)
    : gamepad(input), active(current), runningQuality(current.quality), saved(disk), file(std::move(path)),
      loadError(error) {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = io.LogFilename = nullptr;
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows, MAX_PATH);
    const auto fonts = std::filesystem::path(windows) / "Fonts";
    for (const auto* name : {"msyh.ttc", "simsun.ttc", "segoeui.ttf"}) {
        const auto path = fonts / name;
        if (std::filesystem::is_regular_file(path) && io.Fonts->AddFontFromFileTTF(path.string().c_str(), 18)) {
            cjk = path.extension() == ".ttc";
            break;
        }
    }
}

Overlay::~Overlay() {
    gamepad.EndPreview();
    if (initialized) ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
}

bool Overlay::Chord(const PadSample& pad) {
    constexpr auto chord = Bit(SDL_GAMEPAD_BUTTON_BACK) | Bit(SDL_GAMEPAD_BUTTON_START);
    return (pad.buttons & chord) == chord;
}

void Overlay::Open() {
    WpadFocus(false);
    draft = active;
    open = true;
    Page(Basic);
    if (draft.chinese && !cjk) status = Status::NoFont;
    ImGui::GetIO().ClearInputMouse();
}

void Overlay::Suspend() {
    if (calibration) status = Status::Canceled;
    calibration.reset();
    preview = {};
    gyroPreview = {};
    sensors = {};
    selected = {};
    controller.clear();
    selectNext = 0;
    recenter = false;
    gamepad.EndPreview();
    capture = Capture::Idle;
}

void Overlay::Discard() {
    Suspend();
    open = false;
    releasing = true;
}

bool Overlay::Persist(const Settings& data) {
    try {
        if (loadError || LoadSettings(file) != saved)
            throw std::runtime_error("Invalid or externally modified OSD configuration");
        SaveSettings(file, data);
        saved = data;
        return true;
    } catch (const std::exception& error) {
        std::cerr << "[key] " << error.what() << '\n';
        status = Status::Error;
        return false;
    }
}

void Overlay::ToggleFullscreen() {
    active.fullscreen = !active.fullscreen;
    if (open) draft.fullscreen = active.fullscreen;
    // Keep pending menu edits and command-line overrides out of this save.
    auto data = saved;
    data.fullscreen = active.fullscreen;
    Persist(data);
}

void Overlay::Save(bool close) {
    if (calibration || capture != Capture::Idle) return;
    if (draft != active) {
        auto data = draft;
        data.motion = Merge(saved.motion, active.motion, draft.motion);
        if (draft.dlss == active.dlss) data.dlss = saved.dlss;
        if (draft.geometryMotion == active.geometryMotion) data.geometryMotion = saved.geometryMotion;
        if (draft.ultrawide == active.ultrawide) data.ultrawide = saved.ultrawide;
        if (!Persist(data)) return;
        active = draft;
        ConfigureWpad(active.motion, active.controls.keys);
    }
    status = Status::Saved;
    if (close) Discard();
}

void Overlay::Page(int index) {
    Suspend();
    tab = (index + TabCount) % TabCount;
    row = column = 0;
    scroll = true;
    status = Status::None;
}

void Overlay::Reset() {
    if (tab == Bindings) draft.controls = {};
    if (tab == Motion) {
        draft.motion = {};
        draft.calibration = {};
        calibration.reset();
        preview = {};
        gyroPreview = {};
    }
    status = Status::None;
}

void Overlay::Clear() {
    if (!CanClear(draft.controls, row, column)) {
        status = Status::Required;
        return;
    }
    if (column)
        draft.controls.keys[row] = 0;
    else
        draft.controls.pad[row] = -1;
    status = Status::None;
}

void Overlay::Bind(int code) {
    const auto set = [&](auto& slots) {
        const auto it = std::ranges::find(slots, code);
        if (it != slots.end() && it != slots.begin() + row) {
            conflict = int(it - slots.begin());
            capture = Capture::Conflict;
        } else {
            slots[row] = code;
            capture = Capture::Release;
        }
    };
    if (column)
        set(draft.controls.keys);
    else
        set(draft.controls.pad);
}

void Overlay::Swap() {
    auto& c = draft.controls;
    if ((column ? !c.keys[row] : c.pad[row] < 0) && !CanClear(c, conflict, column)) {
        status = Status::Required;
    } else if (column)
        std::swap(c.keys[row], c.keys[conflict]);
    else
        std::swap(c.pad[row], c.pad[conflict]);
    capture = Capture::Release;
}

void Overlay::Change(int direction) {
    status = Status::None;
    const auto step = direction ? direction : 1;
    if (tab == Basic) {
        if (row == 0)
            draft.volume = std::clamp(draft.volume + step, 0, 100);
        else if (cjk)
            draft.chinese = !draft.chinese;
        else
            status = Status::NoFont;
    } else if (tab == Graphics) {
        auto& q = draft.quality;
        if (row == Fullscreen) {
            draft.fullscreen = !draft.fullscreen;
        } else if (row == Ultrawide) {
            draft.ultrawide = !draft.ultrawide;
        } else if (row == Fsr1) {
            if (!NvidiaActive()) draft.fsr1 = !draft.fsr1;
        } else if (row == Nvidia) {
            constexpr int count = int(DlssNames.size());
            if (presentation.status != gx::DlssStatus::MotionDebug)
                draft.dlss = gx::DlssMode((int(draft.dlss) + step + count) % count);
        } else if (row == Vectors) {
            if (draft.dlss != gx::DlssMode::Off && presentation.status != gx::DlssStatus::MotionDebug)
                draft.geometryMotion = !draft.geometryMotion;
        } else if (row == Resolution) {
            const auto& scales = gx::RenderQuality::scales;
            const auto i = int(std::ranges::find(scales, q.scale) - scales.begin());
            q.scale = scales[std::clamp(i + step, 0, int(scales.size()) - 1)];
        } else if (NvidiaActive()) {
            q.samples = q.samples == 4 ? 1 : 4; // Keep the user's FXAA preference for fallback.
        } else {
            const int mode = ((q.samples == 4 ? 2 : 0) + int(q.fxaa) + step + 4) % 4;
            q.samples = mode >= 2 ? 4 : 1;
            q.fxaa = (mode & 1) != 0;
        }
    } else if (tab == Bindings) {
        if (row >= int(Actions.size())) {
            auto& level = row == Actions.size() ? draft.controls.stick : draft.controls.trigger;
            level = std::clamp(level + step, 5, 95);
        } else if (direction)
            column = direction > 0;
        else {
            capture = Capture::Listening;
            deadline = Clock::now() + std::chrono::seconds(15);
            blocked = previous;
        }
    } else {
        auto& m = draft.motion;
        const auto adjust = [step](float& value, float tick, float low, float high) {
            value = std::clamp((std::round(value / tick) + step) * tick, low, high);
        };
        switch (row) {
        case Controller:
            selectNext = step;
            calibration.reset();
            break;
        case Tilt: m.tilt = TiltSource((int(m.tilt) + step + TiltNames.size()) % TiltNames.size()); break;
        case InvertTilt: m.invertTilt = !m.invertTilt; break;
        case Gain: adjust(m.tiltGain, .05f, .25f, 3); break;
        case Aim: m.pointer = PointerSource((int(m.pointer) + step + PointerNames.size()) % PointerNames.size()); break;
        case Speed: adjust(m.sensitivity, .1f, .1f, 5); break;
        case InvertX: m.invertX = !m.invertX; break;
        case InvertY: m.invertY = !m.invertY; break;
        case GyroZone: adjust(m.gyroDeadzone, .001f, 0, .1f); break;
        case StickZone: adjust(m.stickDeadzone, .01f, 0, .9f); break;
        case Keyboard: m.keyboard = !m.keyboard; break;
        case Calibrate:
            if (direction) break;
            if (calibration) {
                calibration.reset();
                status = Status::Canceled;
            } else if (selected.state.gyro && selected.state.accel)
                calibration.emplace();
            break;
        case Recenter:
            if (!direction) recenter = true;
            break;
        case Defaults:
            if (!direction) Reset();
            break;
        }
    }
}

void Overlay::Navigate(unsigned key) {
    if (capture != Capture::Idle) {
        if (key == VK_ESCAPE)
            capture = Capture::Idle;
        else if (capture == Capture::Conflict && key == VK_RETURN)
            Swap();
        else if (capture == Capture::Listening && column && BindableKey(key))
            Bind(key);
        return;
    }
    switch (key) {
    case VK_ESCAPE:
    case VK_INSERT:
    case VK_F10:
        if (calibration) {
            calibration.reset();
            status = Status::Canceled;
        } else
            Save(true);
        break;
    case 'Q': Page(tab - 1); break;
    case 'E':
    case VK_TAB: Page(tab + 1); break;
    case VK_DOWN:
    case VK_UP:
        row = std::clamp(row + (key == VK_DOWN ? 1 : -1), 0, RowCount() - 1);
        scroll = true;
        break;
    case VK_LEFT: Change(-1); break;
    case VK_RIGHT: Change(1); break;
    case VK_SPACE:
    case VK_RETURN: Change(0); break;
    case VK_DELETE:
        if (tab == Bindings && row < Actions.size()) Clear();
        break;
    case 'R': Reset(); break;
    case 'D': Discard(); break;
    case 'S': Save(false); break;
    }
}

bool Overlay::Message(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    const bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
    if (msg == WM_KILLFOCUS || msg == WM_SETFOCUS) {
        focused = msg == WM_SETFOCUS;
        if (!focused) {
            Suspend();
            held.reset();
            altEnter = false;
            mouseDown = false;
            ImGui::GetIO().ClearInputMouse();
        }
        WpadFocus(focused && !open && !releasing);
        return false;
    }
    constexpr LPARAM alt = 1u << 29;
    if (msg == WM_SYSCHAR && wp == VK_RETURN && (lp & alt)) return true;
    if (down || msg == WM_KEYUP || msg == WM_SYSKEYUP) {
        if (wp >= held.size() || (wp == VK_F4 && msg == WM_SYSKEYDOWN)) return false;
        held.set(wp, down);
        const bool repeat = lp & (1u << 30);
        // Consume the entire chord even if Alt is released before Enter.
        if (wp == VK_RETURN) {
            if (down && !repeat) altEnter = msg == WM_SYSKEYDOWN && (lp & alt);
            if (altEnter) {
                if (down && !repeat && focused) ToggleFullscreen();
                if (!down) altEnter = false;
                return true;
            }
        }
        if (open) {
            const bool arrow = wp >= VK_LEFT && wp <= VK_DOWN;
            if (down && focused && (!repeat || (arrow && capture == Capture::Idle))) Navigate(unsigned(wp));
            return true;
        }
        if (releasing) return true;
        if (wp == VK_INSERT || wp == VK_F10) {
            if (focused && down && !repeat) Open();
            return true;
        }
    }
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP) mouseDown = msg == WM_LBUTTONDOWN;
    if (msg == WM_CAPTURECHANGED || (msg == WM_MOUSEMOVE && !(wp & MK_LBUTTON))) mouseDown = false;
    if (msg == WM_MOUSELEAVE && GetCapture() != window) mouseDown = false;
    if (!open && !releasing) return false;
    auto& io = ImGui::GetIO();
    switch (msg) {
    case WM_MOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP: {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
        io.AddMousePosEvent(short(LOWORD(lp)), short(HIWORD(lp)));
        if (msg == WM_LBUTTONDOWN) SetCapture(window);
        if (msg == WM_LBUTTONUP && GetCapture() == window) ReleaseCapture();
        if (msg != WM_MOUSEMOVE) io.AddMouseButtonEvent(0, mouseDown);
        return true;
    }
    case WM_MOUSELEAVE: io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); return true;
    case WM_MOUSEWHEEL: io.AddMouseWheelEvent(0, float(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA); return true;
    }
    return false;
}

void Overlay::Preview(const PadSample& primary, float dt) {
    auto pad = gamepad.Preview(primary, selectNext, controller);
    selectNext = 0;
    if (calibration) {
        if (selected.state.id != pad.state.id || !pad.state.accel || !pad.state.gyro) {
            calibration.reset();
            status = Status::Canceled;
        } else if (const auto bias = calibration->Sample(pad.state, dt)) {
            draft.calibration = {pad.guid, *bias};
            calibration.reset();
            status = Status::Complete;
            recenter = true;
        }
    }
    selected = std::move(pad);
    const auto state = selected.Map(draft.controls, draft.motion, draft.calibration);
    sensors = preview.Update(draft.motion, state, dt, 0, recenter, {});
    // Keep a gyro test dot even when gameplay uses mouse aiming or no pointer.
    if (state.gyro && !sensors.pointer) {
        auto gyro = draft.motion;
        gyro.pointer = PointerSource::Gyro;
        sensors.pointer = gyroPreview.Update(gyro, state, dt, 0, recenter, {}).pointer;
    } else
        gyroPreview = {};
    recenter = false;
}

void Overlay::Tick() {
    const auto now = Clock::now();
    const float dt = std::chrono::duration<float>(now - last).count();
    last = now;
    if (!focused) return;
    const auto pad = gamepad.Poll();
    const auto pressed = pad.Pressed();
    const auto edge = pressed & ~previous;
    previous = pressed;
    const bool neutral = !pad.Pressed(35, 35) && held.none() && !mouseDown;
    if (releasing) {
        if (neutral) {
            releasing = false;
            WpadFocus(true);
        }
        return;
    }
    if (!open) {
        if (Chord(pad)) Open();
        return;
    }
    ImGui::GetIO().DeltaTime = std::clamp(dt, .001f, .1f);
    if (capture != Capture::Idle) {
        if (now >= deadline) {
            capture = Capture::Idle;
            status = Status::Timeout;
        } else if (!column && device && device != pad.state.id)
            capture = Capture::Idle;
        else if (capture == Capture::Release) {
            if (neutral) capture = Capture::Idle;
        } else if (capture == Capture::Conflict || column) {
            if (edge & Bit(SDL_GAMEPAD_BUTTON_EAST))
                capture = Capture::Idle;
            else if (capture == Capture::Conflict && (edge & Bit(SDL_GAMEPAD_BUTTON_SOUTH)))
                Swap();
        } else {
            blocked &= pad.Pressed(35, 35);
            if (const auto input = edge & ~blocked) Bind(std::countr_zero(input));
        }
    } else {
        const bool shoulders = tab == Motion && row == Tilt && preview.Tilt() == TiltSource::Shoulders;
        constexpr std::pair<int, unsigned> navigation[]{
            {SDL_GAMEPAD_BUTTON_DPAD_UP, VK_UP},     {SDL_GAMEPAD_BUTTON_DPAD_DOWN, VK_DOWN},
            {SDL_GAMEPAD_BUTTON_DPAD_LEFT, VK_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, VK_RIGHT},
            {SDL_GAMEPAD_BUTTON_SOUTH, VK_RETURN},   {SDL_GAMEPAD_BUTTON_EAST, VK_ESCAPE},
            {SDL_GAMEPAD_BUTTON_NORTH, 'S'},         {SDL_GAMEPAD_BUTTON_WEST, 'R'},
            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 'Q'}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 'E'}};
        for (auto [button, key] : navigation) {
            if (!(edge & Bit(button)) || (shoulders && (key == 'Q' || key == 'E'))) continue;
            Navigate(key);
            break;
        }
    }
    device = pad.state.id;
    if (open && tab == Motion) Preview(pad, dt);
}

void Overlay::Draw(ID3D11DeviceContext* context, unsigned w, unsigned h, gx::PresentationInfo info) {
    presentation = info;
    if (!initialized) {
        ID3D11Device* device = nullptr;
        context->GetDevice(&device);
        initialized = ImGui_ImplDX11_Init(device, context);
        device->Release();
        if (!initialized) throw std::runtime_error("Cannot initialize OSD renderer");
    }
    auto& io = ImGui::GetIO();
    io.DisplaySize = {float(w), float(h)};
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
    if (open) Layout();
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}
}
