// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/memory.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <iostream>

namespace {
// A fixed working set in cached MEM1. Visit every word once per pass,
// permuted to keep the generated address dynamic. No FIFO, GPU or timers.
constexpr uint32_t Base = 0x80900000;
constexpr uint32_t Words = 4096;
constexpr uint32_t Passes = 2048;

__declspec(noinline) void Run(uint32_t base) {
    for (uint32_t i = 0; i < Words * Passes; ++i) {
        const auto address = base + 4 * ((i * 73) % Words);
        const auto value = MemoryInline::FlatRead32D<12>(address);
        MemoryInline::FlatWriteRam32D<12>(address, value + 1);
    }
}

ULONG64 Cycles() {
    ULONG64 value;
    if (!QueryThreadCycleTime(GetCurrentThread(), &value))
        throw std::runtime_error("QueryThreadCycleTime failed");
    return value;
}
}

int main() {
    Memory::Init(Memory::kMem1Size);
    key::runtime::EnableDolDataWrites(0x80800000);
    Run(Base);
    const auto start = Cycles();
    Run(Base);
    const auto cycles = Cycles() - start;
    for (uint32_t i = 0; i < Words; ++i) {
        if (Memory::Read32(Base + 12 + i * 4) != 2 * Passes) return 1;
    }
#ifdef WIICOMPILED_FASTMEM
    std::cout << "Fastmem,";
#else
    std::cout << "Checked,";
#endif
    std::cout << Words * Passes << ',' << cycles << '\n';
}
