// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "runtime/cpu.h"
#include <format>
#include <stdexcept>

namespace {
template<class F>
auto WithIntegerType(uint32_t type, F op) {
    switch (type) {
    case 4: return op.template operator()<uint8_t>();
    case 5: return op.template operator()<uint16_t>();
    case 6: return op.template operator()<int8_t>();
    case 7: return op.template operator()<int16_t>();
    default: throw std::runtime_error(std::format("Reserved PSQ type {}", type));
    }
}
}

extern "C" [[noreturn]] void PPC_GqrInvariantViolated(uint32_t index, uint32_t expected, uint32_t value) {
    throw std::runtime_error(std::format("GQR{} expected 0x{:08X}, got 0x{:08X} at guest 0x{:08X}",
        index, expected, value, RecompMod::g_currentTranslatedExecutionAddress));
}

template<uint32_t W, bool Stack>
double PPC_PsqLStateFallback(uint32_t gqr, uint32_t addr) {
    static_assert(W <= 1);
    const auto type = (gqr >> 16) & 7;
    const auto scale = (gqr >> 24) & 63;
    if (type == 0) {
        if constexpr (W == 0)
            return Stack ? PpcLoadPairPsqFloatStackInline(addr) : PpcLoadPairPsqFloatFastInline(addr);
        else
            return Stack ? PpcLoadSinglePsqFloatStackInline(addr) : PpcLoadSinglePsqFloatFastInline(addr);
    }
    return WithIntegerType(type, [&]<class T>() {
        if constexpr (W == 0)
            return Stack ? PpcLoadPairPsqIntegerStackInline<T>(addr, scale)
                         : PpcLoadPairPsqIntegerFastInline<T>(addr, scale);
        else
            return Stack ? PpcLoadSinglePsqQuantizedStackInline<T>(addr, scale)
                         : PpcLoadSinglePsqQuantizedFastInline<T>(addr, scale);
    });
}

template<uint32_t W, bool Stack>
void PPC_PsqStStateFallback(uint32_t gqr, uint32_t addr, double value) {
    static_assert(W <= 1);
    const auto type = gqr & 7;
    const auto scale = (gqr >> 8) & 63;
    if (type == 0) {
        if constexpr (W == 0)
            return Stack ? PpcStorePairPsqFloatStackInline(addr, value) : PpcStorePairPsqFloatFastInline(addr, value);
        else
            return Stack ? PpcStoreSinglePsqFloatStackInline(addr, value) : PpcStoreSinglePsqFloatFastInline(addr, value);
    }
    WithIntegerType(type, [&]<class T>() {
        if constexpr (W == 0)
            Stack ? PpcStorePairPsqQuantizedStackInline<T>(addr, value, scale)
                  : PpcStorePairPsqQuantizedFastInline<T>(addr, value, scale);
        else
            Stack ? PpcStoreSinglePsqQuantizedStackInline<T>(addr, value, scale)
                  : PpcStoreSinglePsqQuantizedFastInline<T>(addr, value, scale);
    });
}

template double PPC_PsqLStateFallback<0, false>(uint32_t, uint32_t);
template double PPC_PsqLStateFallback<0, true>(uint32_t, uint32_t);
template double PPC_PsqLStateFallback<1, false>(uint32_t, uint32_t);
template double PPC_PsqLStateFallback<1, true>(uint32_t, uint32_t);
template void PPC_PsqStStateFallback<0, false>(uint32_t, uint32_t, double);
template void PPC_PsqStStateFallback<0, true>(uint32_t, uint32_t, double);
template void PPC_PsqStStateFallback<1, false>(uint32_t, uint32_t, double);
template void PPC_PsqStStateFallback<1, true>(uint32_t, uint32_t, double);

extern "C" double PPC_PsqL(uint32_t addr, uint32_t w, uint32_t i) {
    const auto gqr = key::runtime::ActiveCpu().gqr[i & 7];
    return w ? PPC_PsqLStateFallback<1, false>(gqr, addr)
             : PPC_PsqLStateFallback<0, false>(gqr, addr);
}

extern "C" void PPC_PsqSt(uint32_t addr, double value, uint32_t w, uint32_t i) {
    const auto gqr = key::runtime::ActiveCpu().gqr[i & 7];
    if (w) PPC_PsqStStateFallback<1, false>(gqr, addr, value);
    else PPC_PsqStStateFallback<0, false>(gqr, addr, value);
}
