// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "runtime/gx_fifo.h"
#include "runtime/memory.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>
#ifdef WIICOMPILED_FASTMEM
#include "../src/fastmem.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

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

constexpr uint32_t Outer = 0x80001000, Inner = 0x80001004;

MKW_TRANSLATED_ENTRY(InnerBody)
MKW_DECLARE_TRANSLATED_BODY(InnerBody) {
    Check(TryGetCpuContext() == ctx && RecompMod::g_currentTranslatedExecutionAddress == Inner,
          "Wrong context or indirect target");
    Check(PPC_ReadSpr(8) == 0xDEAD && PPC_ReadSpr(9) == Inner, "SPR state lost");
    ctx->fpr[15].raw = 11;
    ctx->fpr[16].raw = 12;
    PPC_WriteSpr(915, 7);
    ctx->gpr[3] = MemoryInline::FlatRead32D<-4>(ctx->gpr[3]);
}

MKW_TRANSLATED_ENTRY(OuterBody)
MKW_DECLARE_TRANSLATED_BODY(OuterBody) {
    Check(g_mkwHostNiActive && TryGetCpuContext() == ctx, "FPSCR or active context missing");
    PPC_WriteSpr(8, 0xDEAD);
    PPC_WriteSpr(9, Inner);
    InvokeIndirectCpu(ctx->ctr, ctx);
    Check(RecompMod::g_currentTranslatedExecutionAddress == Outer &&
          ctx->fpr[15].raw == 5 && ctx->fpr[16].raw == 12 && PPC_ReadSpr(915) == 7,
          "Nested dispatch did not restore the selected registers");
}

void TestCpu() {
    Check(!TranslatedFunctionRegistry::FindByAddressPtr(Inner), "Unexpected guest entry");
    static RawDispatchRecord entries[]{
        MKW_GUARDED_INDIRECT_RECORD(Inner, InnerBody, 1u << 15)
    };
    static const StaticIndirectDispatchPage page{0, 1};
    static StaticIndirectDispatchSegment segments[256]{};
    segments[0x80] = {&page, 1, 1};
    static const StaticIndirectDispatchTable table{"synthetic", segments, entries, 1};
    const StaticIndirectDispatchTableRegistrar indirect(&table);
    const BulkTranslatedFunctionRecord records[]{
        {Outer, "outer", OuterBody, FunctionKind::BaseTranslated, false, 1u << 16,
         0, 0, false, MKW_TRANSLATED_BODY_POINTER(OuterBody)},
        {Inner, "inner", InnerBody, FunctionKind::BaseTranslated, false, 1u << 15,
         0, 0, false, MKW_TRANSLATED_BODY_POINTER(InnerBody)}
    };
    const BulkTranslatedFunctionRegistrar bulk(records, 2);
    Throws<std::invalid_argument>([&] { RegisterBulkTranslatedFunctions(records, 1); }, "Duplicate");
    Check(!TranslatedFunctionRegistry::FindRawByAddressPtr(Inner), "Published before Finalize");
    segments[0x80].firstPage = 2;
    Throws<std::invalid_argument>([] { TranslatedFunctionRegistry::Finalize(); }, "Stale");
    Check(!TranslatedFunctionRegistry::IsLookupPublished(), "Published mismatched table");
    segments[0x80].firstPage = 1;
    entries[0].body = MKW_TRANSLATED_BODY_POINTER(OuterBody);
    Throws<std::invalid_argument>([] { TranslatedFunctionRegistry::Finalize(); }, "Stale");
    entries[0].body = MKW_TRANSLATED_BODY_POINTER(InnerBody);
    constexpr uint32_t native = 0x80001008;
    TranslatedFunctionRegistry::Register({.address = native, .name = "host",
        .rawCpuInvoker = [](CpuContext* cpu) {
            cpu->gpr[3] += 2;
            cpu->gpr[14] = 7;
            cpu->fpr[15].raw = 7;
        }, .kind = FunctionKind::Native});
    TranslatedFunctionRegistry::Finalize();
    Check(TranslatedFunctionRegistry::FindRawByAddressPtr(Inner) == entries, "Missing raw entry");
    Throws<std::logic_error>([&] { RegisterBulkTranslatedFunctions(records, 1); }, "finalized");

    CpuContext cpu{};
    InvokeDirectCpu<native>(&cpu);
    InvokeIndirectCpu(native, &cpu);
    Check(cpu.gpr[3] == 4 && !cpu.gpr[14] && !cpu.fpr[15].raw, "Native fallback or register guards");
    cpu.fpscr = 4;
    cpu.gpr[3] = 0xC0000014;
    cpu.fpr[15].raw = 5;
    Memory::Write32(0x10, 0x12345678);
    const auto saved = MkwGetHostFpControl();
    InvokeDirectCpu<Outer>(&cpu);
    Check(cpu.gpr[3] == 0x12345678 && cpu.fpr[16].raw == 0, "Bad return value or FPR guard");
    cpu.gpr[3] = 0xDEAD0004;
    Throws<Memory::AccessViolation>([&] { InvokeDirectCpu<Outer>(&cpu); }, "guest 0x80001004");
    Check(!TryGetCpuContext() && RecompMod::g_currentTranslatedExecutionAddress == 0 &&
          cpu.fpr[15].raw == 5 && cpu.fpr[16].raw == 0 && MkwGetHostFpControl() == saved,
          "Failed call leaked guest state");
    Throws<std::runtime_error>([&] { InvokeIndirectCpu(Inner + 1, &cpu); }, "0x80001005");
    Throws<std::logic_error>([] { PPC_ReadSpr(8); }, "outside");
}

void TestRam() {
    constexpr uint32_t page = MemoryInline::kPageSize;
    Memory::Init(key::runtime::RamConfig(page + 16, 64));
    MemoryInline::FlatWriteRam32D<1>(0x80000000, 0xAABBCCDD);
    Check(Memory::Read8(1) == 0xAA && Memory::Read16(0xC0000002) == 0xBBCC &&
          Memory::Read32(0x80000001) == 0xAABBCCDD, "MEM1 aliases or big endian");
    Memory::Write64(0xD0000001, 0x0123456789ABCDEFull);
    Check(Memory::Read32(0x10000001) == 0x01234567 &&
          Memory::Read64(0x90000001) == 0x0123456789ABCDEFull &&
          Memory::Read8(1) == 0xAA, "MEM2 alias or bank separation");

    Memory::Write64(page - 3, 0xFFEEDDCCBBAA9988ull);
    Check(Memory::Read64(0x80000000 + page - 3) == 0xFFEEDDCCBBAA9988ull,
          "Cross-page access failed");
    MemoryInline::FlatWriteFloat32(0x80000020, 1.0 + 0x1.8p-24);
    Check(Memory::Read32(32) == 0x3F800000 && Memory::ReadFloat32(32) == 1.0f,
          "stfs must use guest narrowing");
    Memory::WriteFloat64(40, -2.5);
    Check(Memory::ReadFloat64(40) == -2.5 && Memory::Read32(40) == 0xC0040000, "Double bits");

    auto* range = MemoryInline::ResolveRangeHost(48, 0, 4, true, true);
    MemoryInline::WriteResolved32(range, 0, 48, 17);
    Check(!range && MemoryInline::ReadResolved32(range, 0, 48) == 17, "Checked range fallback");
    Check(Memory::Contains(page + 15) && !Memory::Contains(page + 15, 2) &&
          !Memory::Contains(1, SIZE_MAX) && !Memory::Contains(0, 0) &&
          !key::runtime::ResolveGuestRam(UINT32_MAX, 2), "Invalid RAM span accepted");
    Memory::Write8(page + 15, 0x55);
    Check(!Memory::TryWrite32(page + 15, 0) && Memory::Read8(page + 15) == 0x55,
          "Partial out-of-bounds write");
    auto bad = key::runtime::RamConfig(64, 0);
    bad.regions.back().sizeBytes = 32;
    Throws<std::invalid_argument>([&] { Memory::Init(bad); }, "alias");
    Check(Memory::Read8(page + 15) == 0x55, "Failed Init replaced RAM");
}

#ifdef WIICOMPILED_FASTMEM
void TestReservation() {
    Memory::Reset();
    auto* hole = MKW_FLAT_GUEST_BASE + 0x50000000;
    auto* conflict = VirtualAlloc(hole, 65536, MEM_RESERVE, PAGE_NOACCESS);
    Check(conflict == hole, "Failed to arrange a reservation conflict");
    Throws<std::runtime_error>([] { Memory::Init(64); }, "reserve 4 GiB");
    Check(Memory::DescribeRegions().empty() && VirtualFree(conflict, 0, MEM_RELEASE),
          "Reservation failed to preserve an unrelated mapping");

    // Force MapViewOfFile3 to reject a second alias larger than the section.
    Throws<std::runtime_error>([] {
        key::runtime::FastmemMapping mapping;
        mapping.Map(0, 0, 65536);
        mapping.Map(0, 0x80000000, 131072);
    }, "map guest RAM");
    Memory::Init(64);
    MEMORY_BASIC_INFORMATION info{};
    Check(VirtualQuery(hole, &info, sizeof(info)) && info.State == MEM_RESERVE,
          "Guest hole did not stay reserved");
    Memory::Reset();
    Check(VirtualQuery(hole, &info, sizeof(info)) && info.State == MEM_FREE,
          "Reset leaked reservation");
}
#endif

void TestScalarWindows() {
    using namespace MemoryInline;
    using namespace key::runtime;
    constexpr uint32_t p = kPageSize;
    auto config = RamConfig(3*p, 3*p+3);
    std::ranges::reverse(config.regions);
    Memory::Init(config);
    EnableDolDataWrites(0x80000400);
    for (const auto& view : config.regions) {
        const uint32_t base = view.baseAddress;
        const uint32_t physical = base & 0x3FFFFFFF;
        const uint32_t end = base + uint32_t(view.sizeBytes);
        const auto a = base + 2*p - 3;
        FlatWriteRam32D<-3>(base + 2*p, base ^ 0xABCDEF01);
        Check(FlatRead32D<1>(a-1) == (base ^ 0xABCDEF01) &&
              Memory::Read32(physical + 2*p - 3) == (base ^ 0xABCDEF01),
              "Unaligned scalar did not reach all aliases");
#ifdef WIICOMPILED_FASTMEM
        Check(DirectScalar(a, kDirectWrite) == MKW_FLAT_GUEST_BASE + a &&
              DirectScalar(a, kDirectRead) == MKW_FLAT_GUEST_BASE + a &&
              !DirectScalar(end-1, kDirectRead), "Incorrect direct permissions");
        auto* host = ResolveGuestRam(physical + 2*p - 3, 4);
        Check(host != MKW_FLAT_GUEST_BASE + a && host[0] == uint8_t((base >> 24) ^ 0xAB),
              "Host view did not share the guest section");
        host[1] = 0x56;
        Check(MKW_FLAT_GUEST_BASE[a+1] == 0x56 && FlatRead8(a+1) == 0x56,
              "Host write invisible in fixed mapping");
#endif
        Memory::Write32(end-4, 0x12345678);
        Throws<Memory::AccessViolation>([&] { FlatWriteRam32(end-2, 0); }, "Unmapped");
        Throws<Memory::AccessViolation>([&] { FlatRead32(end-2); }, "Unmapped");
        Check(FlatRead32(end-4) == 0x12345678, "Partial write at RAM boundary");
    }
    FlatWriteRam32D<4>(UINT32_MAX-3, 0x89ABCDEF);
    Check(FlatRead32D<4>(UINT32_MAX-3) == 0x89ABCDEF, "RAM displacement did not wrap");
    Throws<Memory::AccessViolation>([] { FlatWriteRam32D<-2>(1, 0); }, "0xFFFFFFFF");
    Throws<Memory::AccessViolation>([] { FlatWriteRam32(0x50000000, 0); }, "Unmapped");
    Memory::Init(64);
    Check(!FlatRead32(0), "Reinit retained RAM bytes");
    Throws<Memory::AccessViolation>([] { FlatRead32(0x90100000); }, "Unmapped");
}

void TestRanges() {
    using namespace MemoryInline;
    constexpr uint32_t page = kPageSize, a = 0x80000000 + page + 1;
    Memory::Init(3*page);
    key::runtime::EnableDolDataWrites(0x80000400);
    Check(!ResolveRangeHost(a, 0, 0, true, true) && !ResolveRangeHost(a, 0, page+1, true, false) &&
          !ResolveRangeHost(a, 0, 16, false, false) && !ResolveRangeHost(page-1, 0, 2, true, false) &&
          !ResolveRangeHost(UINT32_MAX, 0, 2, true, false) && !ResolveRangeHost(0, 0, 4, false, true) &&
          !ResolveRangeHost(0, 0, 4, true, true) && !ResolveRangeHost(0xCC008000, 0, 16, false, true),
          "Invalid, mixed text or MMIO range accepted");
    auto* data = ResolveRangeHost(a+8, -8, 16, true, true);
#ifdef WIICOMPILED_DATA_RANGES
    Check(data && ResolveRangeHost(UINT32_MAX, 1, 16, true, false) &&
          ResolveRangeHost(a, 0, 16, false, true), "Valid negative offset, wrap or permission");
    Check(WriteResolvedPair32(data, 0, 0x0123456789ABCDEFull) &&
          WriteResolvedPair16(data, 8, 0xFEDCBA98), "Pair write");
    const auto words = ReadResolvedPair32(data, 0);
    const auto halves = ReadResolvedPair16(data, 8);
    Check(words.valid && words.first == 0x01234567 && words.second == 0x89ABCDEF &&
          halves.valid && halves.first == 0xFEDC && halves.second == 0xBA98 &&
          Memory::Read8(page+1) == 1 && Memory::Read8(page+12) == 0x98, "Big endian pair order");
#else
    Check(!data, "Disabled regular range resolved");
#endif
}

void TestDeferredRam() {
    using namespace key::runtime;
    using namespace MemoryInline;
    constexpr auto p = kPageSize;
    Memory::Init(RamConfig(3*p, p+6));
    EnableDolDataWrites(0x80000400);
    FlatWrite8D<-1>(p+1, 0xAB);
    FlatWrite16D<1>(p, 0xCDEF);
    FlatWrite32D<-4>(p+7, 0x12345678);
    Check(Memory::Read64(0x80000000+p) == 0xABCDEF1234567800ull, "Displaced integer stores");
    FlatWriteFloat32D<8>(p, 1.0 + 0x1.8p-24);
    FlatWriteFloat32NativeD<12>(p, -0.0f);
    FlatWriteFloat32KnownSingleD<16>(p, 2.0);
    FlatWriteFloat32ShadowD<20>(p, 3.0, 3.0f);
    FlatWriteFloat64D<24>(p, -2.5);
    Check(Memory::Read64(p+8) == 0x3F80000080000000ull &&
          Memory::Read64(p+16) == 0x4000000040400000ull &&
          Memory::ReadFloat64(p+24) == -2.5, "Displaced floating stores");
    FlatWrite32D<4>(UINT32_MAX-3, 0xABCD);
    Check(Memory::Read32(0) == 0xABCD, "Displaced address wrap");
    Throws<Memory::AccessViolation>([]{ FlatWrite32D<-1>(3*p, 0); }, "Unmapped");
    Check(g_fullReadablePageBias[0x800] && !g_fullWritablePageBias[0x800] &&
          g_fullWritablePageBias[0x801] && !g_fullReadablePageBias[0x802] &&
          !g_fullReadablePageBias[0x900], "Bad DOL text or short page bias");
    unsigned calls = 0;
    auto fill = [&](uint8_t byte) {
        return [&,byte](std::span<uint8_t> dst) { ++calls; std::ranges::fill(dst, byte); };
    };
    DeferRamWrite(p, 64, fill(1));
    DeferRamWrite(p, 64, fill(2));
    DeferRamWrite(p, 32, fill(3));
    Check(GuestRamPage(p).empty() && GuestRamPage(0xC0000000+p).empty() &&
          GuestRamPage(p-1).size() == 1 && GuestRamPage(0x90000000+p).size() == 6 &&
          GuestRamPage(0xCC008000).empty(), "Array view exceeded readable RAM");
    Check(Memory::Contains(p, 64) && !GetPointerFast(p, 1) && !GetPointerFast(0x80000000+p-1, 8) &&
          !g_fullWritablePageBias[0xC01] && !Memory::Read8(p+64) && !calls, "Early or bypassed writeback");
    Check(Memory::Read64(0xC0000000+p-1) == 0x0003030303030303ull && calls == 2 &&
          Memory::Read8(p+32) == 2 && g_fullWritablePageBias[0xC01], "Alias overlap or page restoration");
    Check(GuestRamPage(p).size() == p && DeferredWriteStats().copies == 2, "Restored array view");
    DeferRamWrite(p, 64, fill(4));
    WriteStack32(0x80000000+p, 0x11223344);
    Check(Memory::Read64(p) == 0x1122334404040404ull, "Stack store overwritten by delayed copy");
    DeferRamWrite(0x10000000, 64, fill(5));
    FlatZero32(0xD0000001);
    Check(Memory::Read32(0x90000000) == 0 && Memory::Read8(0x10000020) == 5, "dcbz lost");
    DeferRamWrite(0x10000000, 64, fill(6));
    Check(*ResolveGuestRam(0x90000000, 1) == 6 && calls == 5, "FIFO read missed deferred copy");
    Throws<std::invalid_argument>([&]{ DeferRamWrite(3*p-1, 2, fill(7)); }, "Invalid");
    DeferRamWrite(p, 32, fill(8));
    Memory::Init(64);
    Check(!g_deferredReadCoveredPages[0x801] && !g_fullPageBias[0x800] &&
          !g_fullWritablePageBias[1] && calls == 5, "Init retained pending RAM state");
    Throws<Memory::AccessViolation>([]{ Memory::Read64(63); }, "Unmapped");
}

void TestDeferredEdges() {
    using namespace MemoryInline;
    using namespace key::runtime;
    constexpr auto p = kPageSize;
    constexpr auto boundary = Memory::kMem2PhysicalBase + p;
    constexpr auto cached = Memory::kMem2CachedBase + p;
    constexpr auto uncached = Memory::kMem2UncachedBase + p;
    Memory::Init(RamConfig(0, 3*p));
    EnableDolDataWrites(0x80000400);
    unsigned calls = 0;
    auto snapshot = [&](std::span<uint8_t> dst) {
        ++calls;
        std::ranges::fill(dst, 0x55);
    };
    // An eight-byte scalar starting on the preceding page can touch offsets
    // 0..6. A copy beginning at offset 7 leaves that entire page usable.
    DeferRamWrite(boundary+7, 256, snapshot);
    Check(g_fullReadablePageBias[(cached-1) >> kPageShift] &&
          g_fullWritablePageBias[(uncached-1) >> kPageShift], "Overblocked preceding page");
    Memory::Write64(cached-1, 0x0102030405060708);
    constexpr auto controller = cached + 7 + 256 + 32;
    for (uint32_t i = 0; i < 364; ++i)
        FlatWriteRam32D<4>(controller - 4 + (i % 256) * 4, i);
    Check(!ResolveRangeHost(cached, 7, 16, true, true) && !ResolveStackRangeHost(uncached+7, 16) &&
          FlatRead32(controller) == 256 && !calls && !DeferredWriteStats().copies,
          "Adjacent writes or speculative resolution flushed the snapshot");
    Check(FlatRead32(uncached+6) == 0x08555555 && calls == 1, "Missing aliased readback");
    const auto first = DeferredWriteStats();
    Check(first.edgeMisses == 365 && !first.coarseMisses && first.edgeHits == 1 && !first.fullHits,
          "Unexpected partial-page statistics");

    DeferRamWrite(boundary+6, 256, snapshot);
    uint8_t* pointer{};
    Check(!TryGetWritablePointerFast(uncached-1, 8, pointer) && !GetPointerFast(cached-1, 8),
          "Straddling pointer bypassed a pending copy");
    FlatWriteRamFloat64(uncached-1, -0.0);
    Check(calls == 2 && Memory::Read64(cached-1) == 0x8000000000000000ull &&
          FlatRead8(cached+7) == 0x55, "Cross-page store lost the snapshot tail");

    Check(TakeWritebackEvents().empty(), "Writeback trace enabled by default");
    EnableWritebackProfiling(true);
    // The access only hits the newest copy. The two earlier writes overlap
    // transitively by 16 bytes and one byte. An independent XFB stays queued
    // even when a later producer completes and the next one throws.
    DeferRamWrite(boundary+128, 32, snapshot, true);
    DeferRamWrite(boundary-31, 32, snapshot, true);
    unsigned attempts = 0;
    DeferRamWrite(boundary, 32, [&](std::span<uint8_t> dst) {
        if (++attempts == 1) throw std::runtime_error("Synthetic snapshot failure");
        std::ranges::fill(dst, 0x33);
    });
    DeferRamWrite(boundary+16, 32, snapshot);
    Throws<std::runtime_error>([&] { FlatRead32(cached+32); }, "Synthetic snapshot failure");
    Check(calls == 3 && DeferredWriteStats().copies == 3 && !GetPointerFast(uncached, 1),
          "Failed producer released the wrong pages");
    FlatWriteRam8(cached-1, 0xAA);
    Check(attempts == 1 && FlatRead32(uncached+14) == 0x33335555 && attempts == 2 &&
          FlatRead8(boundary-1) == 0xAA && calls == 4 && DeferredWriteStats().copies == 5,
          "Writeback retry replayed completed work or changed FIFO order");
    const auto events = TakeWritebackEvents();
    Check(events.size() == 3 && events[0].xfb && !events[0].overlaps &&
          events[0].access == boundary+32 && events[0].length == 4 &&
          events[0].destination == boundary-31 && events[0].bytes == 32 &&
          events[0].batch != events[1].batch && events[1].batch == events[2].batch &&
          !events[1].xfb && events[1].access == boundary+14 && events[1].overlaps &&
          events[2].overlaps && events[2].destination == boundary+16 && TakeWritebackEvents().empty(),
          "Writeback diagnostics lost alias, retry or overlapping copies");
    Check(!GetPointerFast(cached+128, 1) && FlatRead8(uncached+128) == 0x55 && calls == 5,
          "Independent XFB lost after retry");
    constexpr auto page = GuestFlat::kGuestPageSize;
    DeferRamWrite(boundary + page, page, snapshot);
    FlatRead8(uncached + 3*page);
    Check(FlatRead8(cached + 2*page-1) == 0x55 && DeferredWriteStats().fullHits == 1 &&
          DeferredWriteStats().coarseMisses == 1, "Full-page and coarse misses were not distinguished");
    TakeWritebackEvents();
    for (unsigned i=0; i<9; ++i) DeferRamWrite(boundary+i*64, 32, snapshot);
    const auto capacity = TakeWritebackEvents();
    Check(capacity.size()==8 && std::ranges::all_of(capacity, [&](const auto& event) {
        return !event.length && !event.overlaps && event.batch == capacity.front().batch;
    }), "Capacity flush reported as a RAM hit");
    Memory::Reset();
}

void TestSelectiveWriteback() {
    using namespace key::runtime;
    using namespace MemoryInline;
    constexpr auto p = kPageSize;
    constexpr auto texture = Memory::kMem2PhysicalBase + p;
    constexpr auto xfb = texture + 64;
    constexpr auto cached = Memory::kMem2CachedBase + p;
    constexpr auto uncached = Memory::kMem2UncachedBase + p;
    Memory::Init(RamConfig(0, 3*p));
    EnableDolDataWrites(0x80000400);
    EnableWritebackProfiling(true);
    auto fill = [](uint8_t value) {
        return [value](std::span<uint8_t> dst) { std::ranges::fill(dst, value); };
    };
    // A small texture replaces the first quarter of the RAM image. The XFB
    // starts at its exclusive end, on the same page and before it in FIFO order.
    std::fill_n(Memory::GetPointer(texture, 64), 64, 0x11);
    DeferRamWrite(xfb, 32, fill(0x22), true);
    DeferRamWrite(texture, 16, fill(0x33));
    auto* image = ResolveGuestRam(uncached, 64);
    const auto first = TakeWritebackEvents();
    Check(image && image[0] == 0x33 && image[15] == 0x33 && image[16] == 0x11 && image[63] == 0x11 &&
          first.size() == 1 && first[0].overlaps && !first[0].xfb &&
          !GetPointerFast(cached+64, 1) && GuestRamPage(xfb).empty() && !GetPointerFast(uncached+64, 1),
          "Texture access materialized adjacent XFB or damaged the image tail");
    DeferRamWrite(xfb, 32, fill(0x44), true);
    FlatWriteRam8(cached+65, 0x55);
    const auto second = TakeWritebackEvents();
    Check(second.size() == 1 && second[0].xfb && second[0].overlaps &&
          FlatRead32(uncached+64) == 0x44554444 && DeferredWriteStats().copies == 2 &&
          GetPointerFast(xfb, 1), "XFB replacement or partial aliased store failed");

    // Reading the tail of an older full image need not resolve a newer prefix.
    DeferRamWrite(texture, 64, fill(0x66));
    DeferRamWrite(texture, 16, fill(0x77));
    DeferRamWrite(xfb, 32, fill(0x88), true);
    Check(FlatRead8(cached+16) == 0x66 && DeferredWriteStats().copies == 3,
          "Tail access forced an independent newer copy");
    FlatWriteRam8(uncached+16, 0x99);
    const auto* both = ResolveGuestRam(texture, 96);
    Check(both && both[15] == 0x77 && both[16] == 0x99 && both[63] == 0x66 && both[64] == 0x88 &&
          DeferredWriteStats().copies == 5, "Spanning access missed a copy or replayed the old tail");
    Memory::Reset();
}

void TestDevices() {
    constexpr uint32_t cp = 0xCC000000, pe = 0xCC001000, pi = 0xCC00300C, pipe = 0xCC008000;
    auto& fifo = key::runtime::GraphicsFifo();
    fifo.Reset();
    key::runtime::Pixels() = {};
    Memory::Init(64);
    Check(!Memory::Contains(MemoryInline::kPageSize) && Memory::Read8(1) == 0, "Stale mapping");
    Memory::Write16(cp + 0x24, 63);
    MemoryInline::FlatWrite32D<4>(pi, 63);
    Check(Memory::Read16(cp + 0x24) == 32 && Memory::Read32(pi + 4) == 32, "CP/PI masks");
    Memory::Write16(pe + 10, 1);
    key::runtime::Pixels().SetToken(0xABCD, true);
    Check(key::runtime::Pixels().TokenInterrupt() && Memory::Read16(pe + 14) == 0xABCD, "PE token");
    Memory::Write16(pe + 10, 5);
    Check(!key::runtime::Pixels().TokenInterrupt(), "PE ACK");
    Check(Memory::TryWrite32(0xCD000000, 0x40) && !Memory::TryWrite32(0xCD000004, 1),
          "IPC mailbox can latch an address but must reject direct submission");
    uint32_t value = 7;
    Check(!Memory::TryRead32(cp, value) && value == 7 && !Memory::TryWrite32(pe, 1) &&
          !Memory::TryRead32(pipe, value) && !Memory::TryWrite32(0xCD00000C, 1) &&
          !key::runtime::ResolveGuestRam(cp, 2), "Bad MMIO width, register or RAM pointer");
    Throws<Memory::AccessViolation>([&] { Memory::Write16(cp + 1, 0); }, "0xCC000001");
    Throws<Memory::AccessViolation>([&] { Memory::Write8(pipe + 0x100, 1); }, "MMIO");
    Throws<std::runtime_error>([&] { Memory::TryWrite32(pipe, 0); }, "SPR 921");
    PPC_WriteSpr(921, 0x0C008001);
    Check(PPC_ReadSpr(921) == 0x0C008000, "Wrong WPAR");
    fifo.Configure(key::runtime::ResolveGuestRam);
    auto* range = MemoryInline::ResolveRangeHost(pipe, 4, 8, false, true);
    Check(!range && !MemoryInline::WriteResolvedPair32(range, 0, 0xAABBCCDD00000000ull) &&
          !fifo.Bursts(), "Speculative FIFO write");
    MemoryInline::WriteResolved32(range, 0, pipe + 4, 0xAABBCCDD);
    MemoryInline::WriteResolved32(range, 4, pipe + 8, 0);
    for (int i = 0; i < 23; ++i) Memory::Write8(pipe, 0);
    Check(!fifo.Bursts(), "Short gather committed");
    GX_HLE_FIFO_Write8(0x55);
    Check(fifo.Bursts() == 1 && Memory::Read32(0) == 0xAABBCCDD &&
          Memory::Read8(31) == 0x55 && Memory::Read32(pi + 8) == 32,
          "Direct and MMIO writes did not share the gather pipe");
    fifo.Reset();
    Memory::Reset();
    Check(!Memory::Contains(0) && !Memory::TryRead32(0, value), "Reset retained guest RAM");
}

}

int main() {
    try {
#ifdef WIICOMPILED_FASTMEM
        TestReservation();
#endif
        TestScalarWindows();
        TestRam();
        TestCpu();
        TestRanges();
        TestDeferredRam();
        TestDeferredEdges();
        TestSelectiveWriteback();
        TestDevices();
#ifdef WIICOMPILED_FASTMEM
        std::cout << "Wii memory backend: Fastmem\n";
#else
        std::cout << "Wii memory backend: Checked\n";
#endif
        std::cout << "WiiCompiled guest dispatch, RAM, MMIO and gather passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
