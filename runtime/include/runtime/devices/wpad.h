// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>

struct CpuContext;
namespace key::runtime {
// Win32 virtual keys drive a sideways core Remote on channel 0.
void ResetWpad(bool keyboardConnected);
void WpadKey(uint32_t key, bool down);
void ReleaseWpadKeys();
void PollWpad(CpuContext& cpu);
void WpadCall(CpuContext* context, uint32_t entry);
}
