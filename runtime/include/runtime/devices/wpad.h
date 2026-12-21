// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "runtime/input/motion.h"

struct CpuContext;
namespace key::runtime {
// Keyboard, mouse and the first gamepad share one sideways Remote on channel 0.
using GamepadReader = GamepadState (*)();
void ResetWpad(bool connected, MotionSettings settings = {}, GamepadReader read = nullptr);
void WpadKey(uint32_t key, bool down);
void WpadMouse(std::optional<Pointer> position, bool left);
void WpadFocus(bool active);
void ReleaseWpadKeys();
void PollWpad(CpuContext& cpu);
void WpadCall(CpuContext* context, uint32_t entry);
}
