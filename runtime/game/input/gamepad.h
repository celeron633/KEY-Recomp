// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "runtime/devices/wpad.h"
#include <SDL3/SDL_gamepad.h>
#include <string>

namespace key::runtime {
// Button values match SDL. Each signed stick direction is a separate binding.
enum PadDirection : int {
    LeftXMinus = SDL_GAMEPAD_BUTTON_COUNT, LeftXPlus, LeftYMinus, LeftYPlus,
    RightXMinus, RightXPlus, RightYMinus, RightYPlus, LeftTrigger, RightTrigger, PadInputCount
};
using PadBindings = std::array<int, Actions.size()>;
inline constexpr PadBindings DefaultPad{
    SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT,
    SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST,
    SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_START,
    SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_GUIDE
};
struct Controls {
    KeyboardBindings keys = DefaultKeys; // 0 = unbound
    PadBindings pad = DefaultPad;         // -1 = unbound
    int stick = 50, trigger = 50;
    bool operator==(const Controls&) const = default;
};
struct Calibration {
    std::string guid;
    MotionVector bias{};
    bool operator==(const Calibration&) const = default;
};
struct PadSample {
    GamepadState state;
    uint32_t buttons{};
    std::array<float, SDL_GAMEPAD_AXIS_COUNT> axes{};
    std::string guid;
    uint64_t Pressed(int stick = 50, int trigger = 50) const;
    GamepadState Map(const Controls&, const MotionSettings&, const Calibration&) const;
};

class GamepadInput {
public:
    GamepadInput() = default;
    GamepadInput(const GamepadInput&) = delete;
    GamepadInput& operator=(const GamepadInput&) = delete;
    ~GamepadInput();
    void Open();
    PadSample Poll();
    GamepadState Read() { return Poll().Map({}, {}, {}); }
    // Preview selection never changes the controller used by WPAD.
    PadSample Preview(const PadSample& primary, int direction, std::string& name);
    void EndPreview();
private:
    SDL_Gamepad* pad{};
    SDL_Gamepad* preview{};
    bool ready{};
    uint64_t nextScan{};
};
}
