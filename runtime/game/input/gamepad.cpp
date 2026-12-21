// SPDX-License-Identifier: GPL-3.0-only
#include "gamepad.h"
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <iostream>

namespace key::runtime {
uint64_t PadSample::Pressed(int stick, int trigger) const {
    static_assert(SDL_GAMEPAD_BUTTON_COUNT <= 32 && PadInputCount <= 64);
    uint64_t mask = buttons;
    for (int i = 0; i < 4; ++i) {
        if (std::abs(axes[i]) * 100 >= stick)
            mask |= 1ull << (LeftXMinus + 2*i + (axes[i] > 0));
    }
    if (axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER] * 100 >= trigger) mask |= 1ull << LeftTrigger;
    if (axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] * 100 >= trigger) mask |= 1ull << RightTrigger;
    return mask;
}

GamepadState PadSample::Map(const Controls& controls, const MotionSettings& motion, const Calibration& calibration) const {
    auto out = state;
    const auto pressed = Pressed(controls.stick, controls.trigger);
    const auto used = [&](int code) { return std::ranges::find(controls.pad, code) != controls.pad.end(); };
    constexpr std::array movement{LeftYMinus, LeftYPlus, LeftXMinus, LeftXPlus};
    for (size_t i = 0; i < Actions.size(); ++i) {
        const int code = controls.pad[i];
        if (code < 0) continue;
        if ((pressed & (1ull << code)) || (i < movement.size() && code == DefaultPad[i] &&
            (pressed & (1ull << movement[i])) && !used(movement[i])))
            out.buttons |= Actions[i];
    }
    // Explicit motion sources may share a binding. Auto only uses free axes.
    if (motion.tilt == TiltSource::Auto) {
        if (used(LeftTrigger) || used(RightTrigger)) out.triggers.reset();
        if (used(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) || used(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER))
            out.shoulders.reset();
    }
    if (motion.pointer != PointerSource::RightStick) {
        if (motion.tilt != TiltSource::RightStickX && (used(RightXMinus) || used(RightXPlus))) out.stickX.reset();
        if (motion.tilt != TiltSource::RightStickY && (used(RightYMinus) || used(RightYPlus))) out.stickY.reset();
    }
    if (out.gyro && !guid.empty() && guid == calibration.guid)
        for (int i = 0; i < 3; ++i) (*out.gyro)[i] -= calibration.bias[i];
    return out;
}

namespace {
SDL_Gamepad* OpenPad(SDL_JoystickID id) {
    auto* pad = SDL_OpenGamepad(id);
    if (pad) {
        for (auto sensor : {SDL_SENSOR_ACCEL, SDL_SENSOR_GYRO})
            if (SDL_GamepadHasSensor(pad, sensor)) SDL_SetGamepadSensorEnabled(pad, sensor, true);
    }
    return pad;
}

PadSample Sample(SDL_Gamepad* pad) {
    PadSample sample;
    auto& state = sample.state;
    state.id = SDL_GetGamepadID(pad);
    char guid[33]{};
    SDL_GUIDToString(SDL_GetGamepadGUIDForID(state.id), guid, sizeof(guid));
    sample.guid = guid;
    const auto button = [&](SDL_GamepadButton b) { return SDL_GetGamepadButton(pad, b); };
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
        if (button(SDL_GamepadButton(i))) sample.buttons |= 1u << i;
    for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i)
        sample.axes[i] = std::max(-1.f, SDL_GetGamepadAxis(pad, SDL_GamepadAxis(i)) / 32767.f);
    state.recenter = button(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    if (SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX)) state.stickX = sample.axes[SDL_GAMEPAD_AXIS_RIGHTX];
    if (SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY)) state.stickY = sample.axes[SDL_GAMEPAD_AXIS_RIGHTY];
    if (SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) && SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER))
        state.triggers = sample.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] - sample.axes[SDL_GAMEPAD_AXIS_LEFT_TRIGGER];
    if (SDL_GamepadHasButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) && SDL_GamepadHasButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER))
        state.shoulders = button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) - button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    MotionVector data;
    if (SDL_GamepadSensorEnabled(pad, SDL_SENSOR_ACCEL) && SDL_GetGamepadSensorData(pad, SDL_SENSOR_ACCEL, data.data(), 3))
        state.accel = data;
    if (SDL_GamepadSensorEnabled(pad, SDL_SENSOR_GYRO) && SDL_GetGamepadSensorData(pad, SDL_SENSOR_GYRO, data.data(), 3))
        state.gyro = data;
    return sample;
}
}

GamepadInput::~GamepadInput() {
    EndPreview();
    if (pad) SDL_CloseGamepad(pad);
    if (ready) SDL_Quit();
}

void GamepadInput::Open() {
    SDL_SetMainReady();
    ready = SDL_Init(SDL_INIT_GAMEPAD);
    if (!ready) std::cerr << "[key] Gamepad unavailable: " << SDL_GetError() << '\n';
}

PadSample GamepadInput::Poll() {
    if (!ready) return {};
    // Win32 owns the window and message queue. Only pump SDL's device state.
    SDL_UpdateGamepads();
    SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
    if (pad && !SDL_GamepadConnected(pad)) {
        SDL_CloseGamepad(pad);
        pad = nullptr;
        nextScan = 0;
    }
    if (!pad) {
        const auto now = SDL_GetTicks();
        if (now < nextScan) return {};
        nextScan = now + 500;
        int count = 0;
        auto* ids = SDL_GetGamepads(&count);
        for (int i = 0; i < count && !pad; ++i) pad = OpenPad(ids[i]);
        SDL_free(ids);
        if (!pad) return {};
    }
    return Sample(pad);
}

void GamepadInput::EndPreview() {
    if (preview) SDL_CloseGamepad(preview);
    preview = nullptr;
}

PadSample GamepadInput::Preview(const PadSample& primary, int direction, std::string& name) {
    if (preview && !SDL_GamepadConnected(preview)) EndPreview();
    if (ready && direction) {
        int count = 0;
        auto* ids = SDL_GetGamepads(&count);
        const auto current = preview ? SDL_GetGamepadID(preview) : primary.state.id;
        for (int i = 0; i < count; ++i) {
            if (ids[i] != current) continue;
            const auto next = ids[(i + direction + count) % count];
            EndPreview();
            if (next != primary.state.id) preview = OpenPad(next);
            break;
        }
        SDL_free(ids);
    }
    auto* selected = preview ? preview : pad;
    const char* label = selected ? SDL_GetGamepadName(selected) : nullptr;
    name = label ? label : "";
    return preview ? Sample(preview) : primary;
}
}
