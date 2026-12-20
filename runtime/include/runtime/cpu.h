// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>

struct CpuContext;

namespace key::runtime {
// Register helpers require a context installed by the guest dispatcher.
CpuContext& ActiveCpu();

// Reset the calling thread's emulated CPU between guest runs. A supplied
// clock must return monotonic nanoseconds. The default uses steady_clock.
using CpuClock = uint64_t (*)();
void ResetCpu(CpuClock clock = nullptr);
}
