// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "runtime/input/motion.h"

struct SDL_Gamepad;
namespace key::runtime {
class GamepadInput {
public:
    GamepadInput() = default;
    GamepadInput(const GamepadInput&) = delete;
    GamepadInput& operator=(const GamepadInput&) = delete;
    ~GamepadInput();
    void Open();
    GamepadState Read();
private:
    SDL_Gamepad* pad{};
    bool ready{}, accel{}, gyro{};
    uint64_t nextScan{};
};
}
