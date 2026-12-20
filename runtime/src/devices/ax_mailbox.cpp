// SPDX-License-Identifier: GPL-3.0-only
// RK5E01 uses the new AXWii command layout. See runtime/NOTICE for sources.
#include "runtime/devices/ax_mailbox.h"
#include "runtime/memory.h"
#include <array>
#include <stdexcept>

namespace key::runtime {
void AxMailbox::Start() {
    words_ = 0;
    replies_ = {0xDCD10000}; // DSP_INIT
}

bool AxMailbox::Read(uint32_t& value) {
    if (replies_.empty()) return false;
    value = replies_.front();
    replies_.pop_front();
    return true;
}

void AxMailbox::Send(uint32_t value) {
    if (!words_) {
        if ((value >> 16) == 0xBABE && (value & 0xFFFF)) words_ = value & 0xFFFF;
        else if (value == 0xCDD10000) replies_.push_back(0xDCD10001); // resume
        else if (value != 0xCDD10003) throw std::runtime_error("Unsupported AX task mail");
        return;
    }
    // Count output commands before publishing sync replies and the final yield.
    constexpr std::array<unsigned,14> operands{2,2,2,2,2,5,5,5,13,13,4,5,5,8};
    Memory::GetPointer(value, words_ * 2);
    unsigned outputs = 0;
    for (uint32_t i = 0; i < words_;) {
        const auto cmd = Memory::Read16(value + 2 * i++);
        if (cmd == 0x0E) {
            words_ = 0;
            replies_.insert(replies_.end(), outputs, 0xDCD10004);
            replies_.push_back(0xDCD10002);
            return;
        }
        if (cmd >= operands.size() || operands[cmd] > words_ - i)
            throw std::runtime_error("Invalid AXWii command or operand count");
        if (cmd == 0x0B || cmd == 0x0C) ++outputs;
        i += operands[cmd];
    }
    throw std::runtime_error("Missing AXWii command-list terminator");
}
}
