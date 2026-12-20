// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "runtime/devices/wpad.h"
#include "runtime/rk5e01.h"
#include <iostream>

int main() {
    using namespace key::runtime;
    using namespace key::runtime::rk5e01;
    try {
        Memory::Init(128);
        CpuContext cpu{};
        const auto call = [&](uint32_t entry, uint32_t arg = 0, uint32_t extra = 0) {
            cpu.gpr[3] = 2;
            cpu.gpr[4] = arg;
            cpu.gpr[5] = extra;
            WpadCall(&cpu, entry);
            return cpu.gpr[3];
        };
        call(WPADInit);
        if (call(WPADGetStatus) != 3 || call(WPADProbe, 4) != UINT32_MAX || Memory::Read32(4) != 253)
            throw std::runtime_error("Expected disconnected remote");
        if (call(WPADSetSamplingCallback, 0x80004000) || call(WPADSetSamplingCallback) != 0x80004000)
            throw std::runtime_error("Callback exchange");
        call(WPADSetAutoSamplingBuf, 8, 2);
        if (Memory::Read16(8+40) != 0xFDFF || Memory::Read16(8+82) != 0xFDFF)
            throw std::runtime_error("Invalid WPAD report layout");
        Memory::Write32(120, 0x12345678);
        bool rejected = false;
        try { call(WPADRead, 120); } catch (const Memory::AccessViolation&) { rejected = true; }
        if (!rejected || Memory::Read32(120) != 0x12345678) throw std::runtime_error("Partial WPAD report");
        Memory::Reset();
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
