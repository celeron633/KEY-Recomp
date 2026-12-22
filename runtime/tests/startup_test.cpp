// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "runtime/cpu.h"
#include "runtime/memory.h"
#include <bit>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
void Check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

template<class E, class F>
void Throws(F run, std::string_view expected) {
    try { run(); }
    catch (const E& e) {
        if (std::string_view(e.what()).find(expected) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("Expected failure was not reported");
}

void TestStartup() {
    CpuContext cpu{};
    cpu.fpscr = 0x40000000;
    cpu.fpr[1].raw = 0xFFFFFFFFA0000002ull;
    cpu.gpr[3] = 0x80000010;
    cpu.gpr[4] = 0x80201235;
    const auto saved = MkwGetHostFpControl();
    InvokeDirectCpu<0x80001300>(&cpu);
    Check(cpu.fpscr == 0xC0000006 && cpu.fpr[2].raw == cpu.fpscr, "Translated FPSCR transfer");
    Check(!TryGetCpuContext() && MkwGetHostFpControl() == saved, "Startup leaked host state");
    Check(cpu.gpr[5] == 0x80201234 && Memory::Read16(16) == 0x3412, "L2 poll or sthbrx");
    Check(OSSystemCall() == 0, "Unexpected sc result");
    cpu.gpr[3] = 127;
    Throws<Memory::AccessViolation>([&] { InvokeDirectCpu<0x80001300>(&cpu); }, "guest 0x80001300");
    Check(!TryGetCpuContext() && MkwGetHostFpControl() == saved && Memory::Read8(127) == 0,
          "Failed sthbrx leaked floating-point state or wrote partial bytes");
}

void CheckNi(bool enabled) {
    Check(g_mkwHostNiActive == enabled && g_mkwNiFlushThreshold == (enabled ? kMkwNiFlushThreshold : 0) &&
          (MkwGetHostFpControl() & kMkwFpControlFlushToZeroBits) == (enabled ? kMkwFpControlFlushToZeroBits : 0),
          "NI mirrors and MXCSR diverged");
}

void TestFpscr() {
    CpuContext outer{}, inner{};
    outer.fpscr = 0x12345678;
    CpuContextScope scope(&outer);
    PPC_Mtfsf(0, 0);
    PPC_Mtfsb1(1);
    PPC_Mtfsb1(2);
    Check(outer.fpscr == 0x12345678, "Zero mask or read-only bits");
    PPC_Mtfsf(0x81, std::bit_cast<double>(0x12345678EFFFFFF4ull));
    Check(std::bit_cast<uint64_t>(PPC_Mffs()) == 0x82345674, "FPSCR field order or FEX/VX");
    CheckNi(true);
    Throws<std::runtime_error>([&] {
        CpuContextScope nested(&inner);
        CheckNi(false);
        PPC_Mtfsb1(29);
        CheckNi(true);
        PPC_Mtfsf(1, 0);
        CheckNi(false);
        PPC_TrapWord(4, 7, 7);
    }, "PPC trap");
    Check(TryGetCpuContext() == &outer && outer.fpscr == 0x82345674 && !inner.fpscr, "Nested FPSCR");
    CheckNi(true);
}

void TestRegisters() {
    constexpr uint32_t registers[]{952, 953, 954, 956, 957, 958, 1011};
    auto& cpu = GetPersistentCpuContext();
    cpu.gpr[3] = 1;
    {
        CpuContextScope scope(&cpu);
        for (auto spr : registers) PPC_WriteSpr(spr, 0xA0000000 | spr);
        for (auto spr : registers) Check(PPC_ReadSpr(spr) == (0xA0000000 | spr), "Aliased SPRs");
        PPC_WriteSpr(1017, 0x00201234);
        PPC_WriteSpr(1017, (PPC_ReadSpr(1017) & ~0x00200000u) | 0x80000000u);
        Check(PPC_ReadSpr(1017) == 0x80001234, "L2 enable lost control bits");
        Throws<std::runtime_error>([] { PPC_WriteSpr(955, 1); }, "SPR 955");
        Throws<std::runtime_error>([] { PPC_ReadSpr(955); }, "SPR 955");
        Throws<std::logic_error>([] { key::runtime::ResetCpu(); }, "during");
    }
    Throws<std::logic_error>([] { PPC_ReadSpr(1017); }, "outside");
    key::runtime::ResetCpu();
    CpuContextScope scope(&cpu);
    for (auto spr : registers) Check(!PPC_ReadSpr(spr), "SPR retained after reset");
    Check(!PPC_ReadSpr(1017) && !cpu.gpr[3], "L2 or CPU state retained after reset");
}

void TestTimeBase() {
    static uint64_t now = 1234;
    static unsigned reads = 0;
    key::runtime::ResetCpu([] {
        // Cross the low-word boundary between the first mftb and the second mftbu.
        if (++reads == 3) now += 33;
        return now;
    });
    now += 70'699'050'124; // First nanosecond of tick 0xFFFFFFFF.
    CpuContext cpu{};
    reads = 0;
    InvokeIndirectCpu(0x80001400, &cpu);
    Check(reads == 6 && cpu.gpr[3] == 1 && cpu.gpr[4] == 1 && cpu.gpr[5] == 1,
          "Time base retry returned torn words");
    now += 4000;
    {
        CpuContextScope scope(&cpu);
        Check(PPC_ReadTimeBase() == 0x1000000F4ull && PPC_ReadSpr(269) == 1 && PPC_ReadSpr(268) == 244,
              "Time base sources disagree");
        Throws<std::runtime_error>([] { PPC_WriteSpr(268, 1); }, "SPR 268");
        PPC_WriteSpr(22, 242);
        now += 4000;
        Check(PPC_ReadSpr(22) == 0xFFFFFFFF, "DEC must wrap after 243 ticks");
    }
    key::runtime::ResetCpu([] { return now; });
    now += 1'000'000'000;
    Check(PPC_ReadTimeBase() == 60'750'000, "Time base frequency or origin");
    now += 999'999'999'000'000'000ull;
    Check(PPC_ReadTimeBase() == 60'750'000'000'000'000ull, "Time base conversion overflow");
    key::runtime::ResetCpu();
    const auto before = PPC_ReadTimeBase();
    Check(PPC_ReadTimeBase() >= before, "Time base went backwards");
}

void TestStackRanges() {
    using namespace key::runtime;
    using namespace MemoryInline;
    Memory::Init(3*kPageSize);
    EnableDolDataWrites(0x80000400);
    constexpr auto base = 0x80000000 + kPageSize;
    Check(!ResolveStackRangeHost(base, 0) && !ResolveStackRangeHost(base, 65537) &&
          !ResolveStackRangeHost(base-1, 2) && !ResolveStackRangeHost(0x80000000, 4) &&
          !ResolveStackRangeHost(UINT32_MAX-1, 4) && !ResolveStackRangeHost(0xCC008000, 4),
          "Stack range exceeded its permissions or displacement window");
    for (const auto sp : {base + 1, base + kPageSize - 17}) {
        CpuContext cpu{};
        cpu.gpr[1] = sp;
        for (unsigned i = 0; i < 8; ++i) {
            cpu.gpr[24+i] = 0x10203040 + i;
            Memory::Write32(sp+32+4*i, 0xFFEEDD00+i);
        }
        auto* frame = ResolveStackRangeHost(sp, 32);
#ifdef WIICOMPILED_STACK_RANGES
        Check(bool(frame) == (sp == base+1), "Stack resolution hit or miss");
#else
        Check(!frame, "Disabled stack path hit");
#endif
        InvokeDirectCpu<0x80001600>(&cpu);
        Check(cpu.gpr[3] == 0xFFEEDD04, "Restored stack value not used");
        for (unsigned i = 0; i < 8; ++i)
            Check(Memory::Read32((sp & 0x3FFFFFFF)+4*i) == 0x10203040+i &&
                  cpu.gpr[24+i] == 0xFFEEDD00+i, "Stack GPR order");
    }
    CpuContext cpu{};
    cpu.gpr[1] = base + 3;
    unsigned calls = 0;
    DeferRamWrite(kPageSize, 128, [&](std::span<uint8_t> dst) {
        ++calls;
        std::ranges::fill(dst, 0xAC);
    });
    Check(!ResolveStackRangeHost(cpu.gpr[1], 64) && !calls, "Speculative stack writeback");
    InvokeDirectCpu<0x80001600>(&cpu);
    Check(calls == 1 && cpu.gpr[3] == 0xACACACAC && Memory::Read32(base+3) == 0,
          "Stack fallback did not materialize before the first store");
}

void TestWordRanges() {
    using namespace key::runtime;
    using namespace MemoryInline;
    constexpr auto p = kPageSize;
    constexpr uint32_t src = 0x80000000 + p + 1;
    Memory::Init(4*p);
    EnableDolDataWrites(0x80000400);
    for (unsigned i = 0; i < 4; ++i) Memory::Write32(src+4*i, 0xABCDEF00+i);
    auto copy = [](uint32_t from, uint32_t to) {
        CpuContext cpu{};
        cpu.gpr[3] = from;
        cpu.gpr[4] = to;
        InvokeDirectCpu<0x80001800>(&cpu);
    };
    constexpr uint32_t dst = 0xC0000000 + 2*p + 3;
#if defined(WIICOMPILED_DATA_RANGES) && defined(WIICOMPILED_RANGE_PROFILE)
    const auto before = g_dataRanges;
#endif
    copy(src, dst);
#if defined(WIICOMPILED_DATA_RANGES) && defined(WIICOMPILED_RANGE_PROFILE)
    Check(g_dataRanges.tries-before.tries == 2 && g_dataRanges.hits-before.hits == 2,
          "Expected exactly one resolved read and one resolved write");
#endif
    for (unsigned i = 0; i < 4; ++i)
        Check(Memory::Read32(2*p+3+4*i) == 0xABCDEF00+i, "Four-word copy or pair order");
    copy(src, 2*p-7);
    copy(2*p-7, dst+32);
    Check(Memory::Read32(dst+44) == 0xABCDEF03, "Cross-page range fallback");
    try {
        copy(src, 4*p-8);
        throw std::runtime_error("Expected third word to fail");
    } catch (const Memory::AccessViolation& e) {
        Check(e.address() == 4*p && e.length() == 4 && Memory::Read64(4*p-8) == 0xABCDEF00ABCDEF01ull,
              "Failed store lost the prefix or raised at the wrong address");
    }
    unsigned calls = 0;
    DeferRamWrite(p+1, 32, [&](std::span<uint8_t> data) {
        ++calls;
        std::ranges::fill(data, 0x77);
    });
    Check(!ResolveRangeHost(src, 0, 16, true, false) && !calls, "Speculative range readback");
    copy(src, dst);
    Check(calls == 1 && Memory::Read32(dst+12) == 0x77777777, "Pending source bypassed");
    DeferRamWrite(2*p+3, 32, [&](std::span<uint8_t> data) {
        ++calls;
        std::ranges::fill(data, 0x55);
    });
    copy(src, dst);
    Check(calls == 2 && Memory::Read64(dst+12) == 0x7777777755555555ull, "Partial range overwrite");
    Throws<Memory::AccessViolation>([&] { copy(0xCC000000, dst); }, "0xCC000000");
}

void TestTranslatedFprs() {
    using namespace key::runtime;
    using namespace MemoryInline;
    constexpr auto p = kPageSize;
    Memory::Init(4*p);
    EnableDolDataWrites(0x80000400);
    constexpr uint64_t raw[]{0x8000000000000000ull, 0x7FF82468A0000000ull,
                             0x36A0000000000000ull, 0xBFF8000000000000ull};
    // Negative zero, quiet NaN with payload, smallest single (PSQ flush), -1.5.
    constexpr uint32_t lanes[]{0x80000000, 0x7FC12345, 0, 0xBFC00000};
    for (const auto offset : {p+3, 2*p-25}) {
        CpuContext cpu{};
        cpu.gpr[1] = 0x80000000 + offset;
        for (unsigned i = 0; i < 4; ++i) cpu.fpr[28+i].raw = raw[i];
        Memory::Write8(offset-1, 0xCC);
        Memory::Write8(offset+64, 0xDD);
#if defined(WIICOMPILED_STACK_RANGES) && defined(WIICOMPILED_RANGE_PROFILE)
        const auto before = g_stackRanges;
#endif
        InvokeDirectCpu<0x80001900>(&cpu);
#if defined(WIICOMPILED_STACK_RANGES) && defined(WIICOMPILED_RANGE_PROFILE)
        Check(g_stackRanges.tries == before.tries+1 &&
              g_stackRanges.hits == before.hits+(offset == p+3), "Interleaved FPR bounds");
#endif
        Check(Memory::Read8(offset-1) == 0xCC && Memory::Read8(offset+64) == 0xDD,
              "FPR save wrote outside its slots");
        for (unsigned i = 0; i < 4; ++i) {
            const auto slot = offset + 16*i;
            Check(Memory::Read64(slot) == raw[i] &&
                  Memory::Read32(slot+8) == lanes[i] && Memory::Read32(slot+12) == lanes[i],
                  "Translated stfd/psq_st bit pattern");
        }
        // Fill the second four doubles for the descending eight-register restore.
        Memory::Write64(offset+96, raw[0]);
        Memory::Write64(offset+112, raw[1]);
        cpu.gpr[4] = 0xC0000100;
        InvokeDirectCpu<0x80001A00>(&cpu);
        Check(Memory::Read64(0x100) == raw[1] && Memory::Read64(0x108) == raw[0],
              "Restored FPR payload, sign or order");
    }
    // The final pair extends eight bytes beyond the last double. It must
    // fault before the lower registers are saved, without partial stores.
    CpuContext cpu{};
    cpu.gpr[1] = 4*p - 56;
    cpu.fpr[31].raw = raw[1];
    Memory::Write64(4*p-56, raw[3]);
    Throws<Memory::AccessViolation>([&] { InvokeDirectCpu<0x80001900>(&cpu); }, "0x00400000");
    Check(Memory::Read64(4*p-8) == raw[1] && Memory::Read64(4*p-56) == raw[3],
          "Failed FPR group reordered stores");
}

void TestStackFprs() {
    // Exercise the same SSSE3 stack shuffles used by grouped stfd/psq_st saves.
    auto* stack = Memory::GetPointer(0, 32);
    const double values[]{1.5, -2.25};
    PpcSaveStackFprsInline(stack, stack + 8, values);
    Check(Memory::Read64(8) == 0x3FC000003FC00000ull && Memory::Read64(24) == 0xC0100000C0100000ull,
          "Paired stack byte order");
    double low, high;
    PpcRestoreStackFprsInline(stack, low, high);
    Check(low == values[0] && high == values[1], "Stack FPR restore");
}

void TestQuantization() {
    CpuContext cpu{};
    cpu.gpr[3] = 0x80000020;
    cpu.gpr[1] = 0x80000040;
    cpu.gqr[1] = 0x01070206; // S16 / 2 -> S8 * 4
    cpu.gqr[2] = 0x3F043F05; // U8 * 2 -> U16 / 2
    Memory::Write32(32, 0xFFFB0040);
    Memory::Write8(64, 201);
    InvokeDirectCpu<0x80001500>(&cpu);
    Check(cpu.fpr[1].paired.ps0 == -2.5f && cpu.fpr[1].paired.ps1 == 32 && Memory::Read16(40) == 0xF67F,
          "Translated signed pair scale or saturation");
    Check(cpu.fpr[2].paired.ps0 == 402 && cpu.fpr[2].paired.ps1 == 1 && Memory::Read16(72) == 201,
          "Translated single stack access");

    CpuContextScope scope(&cpu);
    const auto single = PPC_PsqLStateFallback<1, true>(cpu.gqr[2], 64);
    PPC_PsqStStateFallback<1, true>(cpu.gqr[2], 74, single);
    Check(std::bit_cast<uint64_t>(single) == cpu.fpr[2].raw && Memory::Read16(74) == 201,
          "Explicit GQR stack fallback");
    Memory::Write64(80, 0x7F80000180000001ull);
    auto pair = PPC_PsqL(80, 0, 0);
    Check(std::bit_cast<uint64_t>(pair) == 0x7FC0000180000001ull, "PSQ signaling NaN");
    PPC_PsqSt(88, pair, 0, 0);
    Check(Memory::Read64(88) == 0x7FC0000180000000ull, "PSQ signed subnormal store");
    cpu.gqr[3] = 0x00060004;
    Memory::Write16(96, 0x8107);
    pair = PPC_PsqL(96, 0, 3);
    PPC_PsqSt(98, pair, 0, 3);
    Check(PpcGetPs0Inline(pair) == -127 && Memory::Read16(98) == 7, "S8 sign extension or U8 clamp");
    cpu.gqr[4] = 0x00050007;
    Memory::Write16(100, 65535);
    PPC_PsqSt(102, PPC_PsqL(100, 1, 4), 1, 4);
    Check(Memory::Read16(102) == 32767, "U16 to S16 clamp");
    PPC_CheckGqrInvariant(0, 0, 0);
    Throws<std::runtime_error>([] { PPC_CheckGqrInvariant(0, 0, 1); }, "GQR0 expected");
    cpu.gqr[5] = 0x00020001;
    Throws<std::runtime_error>([] { PPC_PsqL(0, 0, 5); }, "type 2");
    Throws<std::runtime_error>([] { PPC_PsqSt(0, 0, 1, 5); }, "type 1");
    Throws<Memory::AccessViolation>([] { PPC_PsqL(121, 0, 0); }, "0x00000079");
    Throws<Memory::AccessViolation>([] { PPC_PsqStStateFallback<1, true>(5, 127, 0); }, "0x0000007F");
    Throws<Memory::AccessViolation>([] { PPC_PsqSt(0xCD000000, 0, 0, 0); }, "MMIO");
}

void TestTrap() {
    for (auto option : {16u, 1u}) {
        Throws<std::runtime_error>([=] { PPC_TrapWord(option, UINT32_MAX, 0); }, "PPC trap");
        PPC_TrapWord(option, 0, UINT32_MAX);
    }
    for (auto option : {8u, 2u}) {
        Throws<std::runtime_error>([=] { PPC_TrapWord(option, 0, UINT32_MAX); }, "PPC trap");
        PPC_TrapWord(option, UINT32_MAX, 0);
    }
    PPC_TrapWord(4, 1, 2);
}
}

int main() {
    try {
        TranslatedFunctionRegistry::Finalize();
        Memory::Init(128);
        TestStartup();
        TestFpscr();
        TestRegisters();
        TestTimeBase();
        TestStackFprs();
        TestQuantization();
        TestTrap();
        TestStackRanges();
        TestWordRanges();
        TestTranslatedFprs();
        Memory::Reset();
        std::cout << "Synthetic PPC startup passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
