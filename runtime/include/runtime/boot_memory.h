// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <vector>

namespace key::runtime {
struct BootData {
    std::vector<uint8_t> dol, boot, bi2, fst, tmd, apploader;
};

struct BootLayout {
    uint32_t entry, arenaHi, bi2, fst;
    uint64_t titleId;
};

// Validate RK5E01 Rev 0 before replacing RAM. Each successful call installs
// fresh MEM1 and MEM2 mappings and invalidates previous guest RAM pointers.
// The returned entry is never invoked here.
BootLayout InitializeBootMemory(const BootData& data);
}
