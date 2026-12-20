// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <deque>

namespace key::runtime {
// AXWii task and command-list timing only. No PCM mixing or audio output.
class AxMailbox {
public:
    void Start();
    bool Read(uint32_t& value);
    void Send(uint32_t value);
private:
    uint32_t words_ = 0;
    std::deque<uint32_t> replies_;
};
}
