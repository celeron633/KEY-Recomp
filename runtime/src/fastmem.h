// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace key::runtime {
// One owner for the fixed reservation, its split placeholders and both sections.
class FastmemMapping {
public:
    FastmemMapping();
    ~FastmemMapping();
    FastmemMapping(const FastmemMapping&) = delete;
    FastmemMapping& operator=(const FastmemMapping&) = delete;

    // Add validated, non-overlapping windows in ascending guest address order.
    void Map(unsigned bank, uint32_t address, size_t bytes);
    uint8_t* Data(unsigned bank) const { return host_[bank]; }

private:
    void Split(uintptr_t end);

    struct Part {
        uintptr_t start;
        bool mapped;
    };
    std::array<Part, 13> parts_{}; // Six windows, up to seven gaps.
    size_t count_{};
    std::array<void*, 2> sections_{};
    std::array<uint8_t*, 2> host_{};
};
}
