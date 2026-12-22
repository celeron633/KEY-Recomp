// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/memory.h"
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>

namespace {
using namespace key::runtime;
using Clock = std::chrono::steady_clock;
constexpr uint32_t Page = GuestFlat::kGuestPageSize;
constexpr uint32_t Start = Memory::kMem2PhysicalBase + Page/2;
constexpr uint32_t Bytes = 3*Page, End = Start + Bytes;
constexpr uint32_t First = (Start + Page-1) & ~(Page-1), Limit = End & ~(Page-1);
constexpr unsigned Rounds = 600;
enum class Mode { Sync, Software, Protected };
struct Counts {
    unsigned calls{}, reads{}, writes{};
} counts;

#ifdef WIICOMPILED_FASTMEM
// Test process only. Never handle faults outside this synthetic copy. The
// sole producer fills preallocated RAM and never calls GPU or guest code.
bool armed;
bool Protect(bool enable) {
    for (uint32_t alias : {0u, 0x80000000u, 0xC0000000u}) {
        DWORD old;
        if (!VirtualProtect(MKW_FLAT_GUEST_BASE + (alias | First), Limit-First,
                            enable ? PAGE_NOACCESS : PAGE_READWRITE, &old)) return false;
        ++counts.calls;
    }
    armed = enable;
    return true;
}

LONG CALLBACK Fault(EXCEPTION_POINTERS* info) {
    const auto& e = *info->ExceptionRecord;
    if (!armed || e.ExceptionCode != EXCEPTION_ACCESS_VIOLATION ||
        e.NumberParameters < 2 || e.ExceptionInformation[0] > 1) return EXCEPTION_CONTINUE_SEARCH;
    const auto address = e.ExceptionInformation[1] - GuestFlat::kFixedFlatGuestBase;
    const auto physical = address & 0x3FFFFFFFu;
    if (address > UINT32_MAX || (address >> 30) == 1 || physical < First || physical >= Limit)
        return EXCEPTION_CONTINUE_SEARCH;
    if (e.ExceptionInformation[0]) ++counts.writes;
    else ++counts.reads;
    if (!Protect(false) || !MemoryInline::ResolveDeferredReads(uint32_t(address), 1))
        return EXCEPTION_CONTINUE_SEARCH;
    return EXCEPTION_CONTINUE_EXECUTION;
}
#endif

void Check(bool ok) {
    if (!ok) throw std::runtime_error("Copy benchmark invariant failed");
}

void Measure(Mode mode, uint32_t at, bool write) {
    Memory::Init(RamConfig(0, 2*MemoryInline::kPageSize));
    EnableDolDataWrites(0x80000400);
    counts = {};
    const bool full = at >= First && at < Limit;
    const bool deferred = mode != Mode::Sync;
    const auto fill = [](std::span<uint8_t> dst) { std::ranges::fill(dst, 0x55); };
    Clock::duration setup{}, adjacent{}, access{};
    for (unsigned i = 0; i < Rounds; ++i) {
        const auto begin = Clock::now();
        if (deferred) DeferRamWrite(Start, Bytes, fill);
        else fill({ResolveGuestRam(Start, Bytes), Bytes});
#ifdef WIICOMPILED_FASTMEM
        if (mode == Mode::Protected) Check(Protect(true));
#endif
        const auto ready = Clock::now();
        for (unsigned n = 0; n < 364; ++n)
            MemoryInline::FlatWriteRam32((End | 0x80000000u) + 32 + 4*n, n);
        const auto before = Clock::now();
        Check(DeferredWriteStats().copies == (deferred ? i : 0));
        const auto addr = at | std::array{0u, 0x80000000u, 0xC0000000u}[i%3];
        const auto start = Clock::now();
#ifdef WIICOMPILED_FASTMEM
        if (mode == Mode::Protected && full) {
            volatile uint8_t* ptr = MKW_FLAT_GUEST_BASE + addr;
            if (write) *ptr = 0xAA;
            else Check(*ptr == 0x55);
        } else
#endif
        {
            if (write) MemoryInline::FlatWriteRam8(addr, 0xAA);
            else Check(MemoryInline::FlatRead8(addr) == 0x55);
#ifdef WIICOMPILED_FASTMEM
            if (armed) Check(Protect(false));
#endif
        }
        access += Clock::now() - start;
        setup += ready - begin;
        adjacent += before - ready;
        Check(Memory::Read8(at) == (write ? 0xAA : 0x55) && Memory::Read8(at+1) == 0x55);
        Check(Memory::Read32(End+32+4*363) == 363);
    }
    const auto s = DeferredWriteStats();
    const auto faults = mode == Mode::Protected && full ? Rounds : 0;
    Check(counts.reads == (write ? 0 : faults) && counts.writes == (write ? faults : 0));
    Check(s.copies == (deferred ? Rounds : 0) && s.fullHits == (full ? s.copies : 0) &&
          s.edgeHits == (full ? 0 : s.copies) && s.edgeMisses == 364*s.copies && !s.coarseMisses);
    const auto ns = [](auto d) { return std::chrono::duration_cast<std::chrono::nanoseconds>(d).count(); };
    std::cout << (deferred ? (mode == Mode::Protected ? "protected" : "software") : "sync")
              << ',' << (full ? "full" : at < First ? "head" : "tail") << ',' << (write ? "write" : "read")
              << ',' << Rounds << ',' << ns(setup) << ',' << ns(adjacent) << ',' << ns(access)
              << ',' << counts.calls << ',' << counts.reads << ',' << counts.writes << ',' << s.edgeMisses
              << ',' << s.copies << ',' << s.elapsedNs << '\n';
}
}

int main() {
#ifdef WIICOMPILED_FASTMEM
    auto* handler = AddVectoredExceptionHandler(1, Fault);
    Check(handler != nullptr);
#endif
    std::cout << "mode,page,access,rounds,setup_ns,adjacent_ns,access_ns,protect,read_faults,write_faults,"
                 "edge_misses,writebacks,writeback_ns\n";
    for (auto at : {Start, First, End-2}) {
        for (bool write : {false, true}) {
            Measure(Mode::Sync, at, write);
            Measure(Mode::Software, at, write);
#ifdef WIICOMPILED_FASTMEM
            Measure(Mode::Protected, at, write);
#endif
        }
    }
#ifdef WIICOMPILED_FASTMEM
    Check(RemoveVectoredExceptionHandler(handler));
#endif
}
