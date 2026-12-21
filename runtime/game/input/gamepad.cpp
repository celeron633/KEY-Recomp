// SPDX-License-Identifier: GPL-3.0-only
#include "gamepad.h"
#define SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <iostream>

namespace key::runtime {
GamepadInput::~GamepadInput() {
    if (pad) SDL_CloseGamepad(pad);
    if (ready) SDL_Quit();
}

void GamepadInput::Open() {
    SDL_SetMainReady();
    ready = SDL_Init(SDL_INIT_GAMEPAD);
    if (!ready) std::cerr << "[key] Gamepad unavailable: " << SDL_GetError() << '\n';
}

GamepadState GamepadInput::Read() {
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
        for (int i = 0; i < count && !pad; ++i) pad = SDL_OpenGamepad(ids[i]);
        SDL_free(ids);
        if (!pad) return {};
        accel = SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL) && SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, true);
        gyro = SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO) && SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, true);
    }

    GamepadState state{.id = SDL_GetGamepadID(pad)};
    const auto button = [&](SDL_GamepadButton b) { return SDL_GetGamepadButton(pad, b); };
    const auto axis = [&](SDL_GamepadAxis a) { return std::max(-1.f, SDL_GetGamepadAxis(pad, a) / 32767.f); };
    const auto x = axis(SDL_GAMEPAD_AXIS_LEFTX), y = axis(SDL_GAMEPAD_AXIS_LEFTY);
    if (button(SDL_GAMEPAD_BUTTON_DPAD_LEFT) || x < -.5f) state.buttons |= MoveLeft;
    if (button(SDL_GAMEPAD_BUTTON_DPAD_RIGHT) || x > .5f) state.buttons |= MoveRight;
    if (button(SDL_GAMEPAD_BUTTON_DPAD_UP) || y < -.5f) state.buttons |= MoveUp;
    if (button(SDL_GAMEPAD_BUTTON_DPAD_DOWN) || y > .5f) state.buttons |= MoveDown;
    if (button(SDL_GAMEPAD_BUTTON_SOUTH)) state.buttons |= Two;
    if (button(SDL_GAMEPAD_BUTTON_EAST)) state.buttons |= One;
    if (button(SDL_GAMEPAD_BUTTON_NORTH)) state.buttons |= WiiA;
    if (button(SDL_GAMEPAD_BUTTON_WEST)) state.buttons |= WiiB;
    if (button(SDL_GAMEPAD_BUTTON_START)) state.buttons |= Plus;
    if (button(SDL_GAMEPAD_BUTTON_BACK)) state.buttons |= Minus;
    if (button(SDL_GAMEPAD_BUTTON_GUIDE)) state.buttons |= Home;
    state.recenter = button(SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    if (SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX)) state.stickX = axis(SDL_GAMEPAD_AXIS_RIGHTX);
    if (SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY)) state.stickY = axis(SDL_GAMEPAD_AXIS_RIGHTY);
    if (SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) && SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER))
        state.triggers = axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) - axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    if (SDL_GamepadHasButton(pad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER) && SDL_GamepadHasButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER))
        state.shoulders = button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) - button(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    MotionVector data;
    if (accel && SDL_GetGamepadSensorData(pad, SDL_SENSOR_ACCEL, data.data(), 3)) state.accel = data;
    if (gyro && SDL_GetGamepadSensorData(pad, SDL_SENSOR_GYRO, data.data(), 3)) state.gyro = data;
    return state;
}
}
