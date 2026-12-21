// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/devices/ax_mailbox.h"
#include "runtime/memory.h"
#include <iostream>

int main() {
    try {
        Memory::Init(0x100000);
        key::runtime::AxMailbox ax;
        ax.Start();
        uint32_t reply;
        auto expect = [&](uint32_t v) {
            if (!ax.Read(reply) || reply != v) throw std::runtime_error("Unexpected DSP reply");
        };
        expect(0xDCD10000);
        // SETUP, OUTPUT, END. An operand resembling END must not stop decoding.
        Memory::Write16(2, 0x0E);
        Memory::Write16(6, 0x0B);
        Memory::Write16(8, 0x8000);
        Memory::Write32(14, 0x1000);
        Memory::Write16(18, 0x0E);
        ax.Send(0xBABE000A);
        ax.Send(0x80000000);
        expect(0xDCD10004);
        expect(0xDCD10002);
        ax.Send(0xCDD10000);
        expect(0xDCD10001);
        for (auto address : {0u, 0xFFFFCu}) {
            ax.Start();
            expect(0xDCD10000);
            Memory::Write32(0x1000, 0xDEADBEEF);
            ax.Send(0xBABE0009);
            bool rejected = false;
            try { ax.Send(address); } catch (const std::runtime_error&) { rejected = true; }
            if (!rejected || ax.Read(reply) || Memory::Read32(0x1000) != 0xDEADBEEF)
                throw std::runtime_error("Partial AX list committed");
        }
        Memory::Reset();
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
