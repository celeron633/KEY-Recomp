// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>

namespace key::gx {
// BP 0x10..0x1F describe how a TEV stage uses a source selected by BP 0x27.
// Wrapping and accumulation can operate without a texture lookup.
struct IndirectCommand {
    uint32_t word;
    unsigned Source() const { return word & 3; }
    unsigned Matrix() const { return (word >> 9) & 3; }
    bool Bump() const { return word & 0x180; }
    bool Wrap() const { return word & 0x7E000; }
    bool AddPrevious() const { return word & 0x100000; }
    bool Samples(unsigned count) const { return Source()<count && (Matrix() || Bump()); }
    bool Reserved() const {
        return (Matrix() && ((word>>11)&3)==3) || ((word>>13)&7)==7 || ((word>>16)&7)==7;
    }
};
}
