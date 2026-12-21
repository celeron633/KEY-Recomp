// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "runtime/input/motion.h"

struct CpuContext;
namespace key::runtime {
// Keyboard, mouse and the first gamepad share one sideways Remote on channel 0.
using GamepadReader = GamepadState (*)();
void ResetWpad(bool connected, MotionSettings settings = {}, GamepadReader read = nullptr);
inline constexpr std::array Actions{MoveUp, MoveDown, MoveLeft, MoveRight, Two, One, WiiA, WiiB, Plus, Minus, Home};
using KeyboardBindings = std::array<unsigned, Actions.size()>;
inline constexpr KeyboardBindings DefaultKeys{0x26,0x28,0x25,0x27,0x20,0x11,'X','Z',0x0D,0x09,0x70};
void ConfigureWpad(const MotionSettings& motion, const KeyboardBindings& keys);
void WpadKey(uint32_t key, bool down);
void WpadButton(RemoteButton button, bool down);
void WpadMouse(std::optional<Pointer> position, bool left);
void WpadFocus(bool active);
void ReleaseWpadKeys();
void PollWpad(CpuContext& cpu);
void WpadCall(CpuContext* context, uint32_t entry);
}
