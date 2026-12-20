// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "runtime/cpu.h"
#include <format>
#include <stdexcept>

namespace {
void WriteFpscr(uint32_t mask, uint32_t bits) {
    auto& fpscr = key::runtime::ActiveCpu().fpscr;
    mask &= ~0x60000000u; // FEX and VX are read-only summaries.
    fpscr = (fpscr & ~mask) | (bits & mask);
    MkwApplyHostNiMode(fpscr);
}
}

extern "C" void PPC_Mtfsf(uint32_t fieldMask, double source) {
    uint32_t mask = 0;
    for (unsigned i = 0; i < 8; ++i)
        if (fieldMask & (1u << i)) mask |= 0xFu << (i * 4);
    if (mask) WriteFpscr(mask, PPC_FprLowWordInline(source));
}

extern "C" void PPC_Mtfsb1(uint32_t bit) {
    const auto mask = 0x80000000u >> (bit & 31);
    WriteFpscr(mask, mask);
}

extern "C" double PPC_Mffs() {
    return PpcBitCastToDoubleInline(key::runtime::ActiveCpu().fpscr);
}

extern "C" void PPC_StoreHalfwordByteReverse(uint32_t addr, uint32_t value) {
    Memory::Write16(addr, __builtin_bswap16(static_cast<uint16_t>(value)));
}

extern "C" void PPC_TrapWord(uint32_t options, uint32_t lhs, uint32_t rhs) {
    const auto a = static_cast<int32_t>(lhs), b = static_cast<int32_t>(rhs);
    if (((options & 16) && a < b) || ((options & 8) && a > b) ||
        ((options & 4) && lhs == rhs) || ((options & 2) && lhs < rhs) ||
        ((options & 1) && lhs > rhs))
        throw std::runtime_error(std::format("PPC trap at 0x{:08X}: TO={}, 0x{:08X}, 0x{:08X}",
            RecompMod::g_currentTranslatedExecutionAddress, options, lhs, rhs));
}

extern "C" uint32_t OSSystemCall() {
    // WiiCompiled's sc boundary. No guest exception delivery yet.
    return 0;
}
