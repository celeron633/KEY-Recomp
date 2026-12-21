// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
#include <deque>

namespace key::runtime {
// Synchronous RK5E01 AXWii task. The DSP owns the buses between command lists.
class AxMailbox {
public:
    void Start();
    bool Read(uint32_t& value);
    void Send(uint32_t value);
private:
    void Execute(uint16_t command, const uint16_t* operands);
    void ProcessVoices(uint32_t address);

    uint32_t words_ = 0;
    std::deque<uint32_t> replies_;
    // SETUP order: main, AUX A/B/C (L, R, S), then four Remote main/AUX pairs.
    std::array<std::array<int32_t, 96>, 12> buses_{};
    std::array<std::array<int32_t, 18>, 8> remote_{};
    std::array<uint16_t, 4> volume_{0x8000, 0x8000, 0x8000, 0x8000};
    uint16_t compressor_ = 0;
};
}
