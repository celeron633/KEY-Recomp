// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/memory.h"
#include "runtime/devices/interrupts.h"
#ifdef WIICOMPILED_FASTMEM
#include "fastmem.h"
#include <memory>
#endif
#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstring>
#include <format>

namespace MemoryInline {
#ifdef WIICOMPILED_FASTMEM
uint8_t g_directAccess[kPageCount]{};
#endif
// The checked host only publishes biases for contiguous ordinary RAM.
PageEntry g_pageTable[kPageCount]{};
uintptr_t g_fullPageBias[kPageCount]{};
uintptr_t g_fullReadablePageBias[kPageCount]{};
uintptr_t g_fullWritablePageBias[kPageCount]{};
const SparseWritablePageTable* g_sparseWritablePageTables[kPageCount]{};
uint8_t g_deferredReadCoveredPages[kPageCount]{};
}
namespace RecompMod {
std::atomic<uint8_t> g_executableWriteGuardPages[kExecutableWriteGuardPageCount]{};
}

namespace {
constexpr size_t MaxPendingWrites = 8;
struct PendingWrite {
    uint32_t address, end;
    uint8_t* destination;
    std::function<void(std::span<uint8_t>)> produce;
    bool xfb;

    bool Overlaps(uint32_t first, uint64_t limit) const {
        return first < end && address < limit;
    }
};
struct Ram {
    key::runtime::WritebackStats writebacks;
    bool profileWrites{};
    uint64_t batch{};
    std::vector<key::runtime::WritebackEvent> events;
    uint32_t textEnd{};
    std::vector<PendingWrite> pending;
#ifdef WIICOMPILED_FASTMEM
    std::unique_ptr<key::runtime::FastmemMapping> mapping;
    uint8_t* Data(unsigned bank) { return mapping->Data(bank); }
#else
    std::array<std::vector<uint8_t>, 2> banks;
    uint8_t* Data(unsigned bank) { return banks[bank].data(); }
#endif
    std::vector<Memory::RegionConfig> views;
};
Ram ram;

unsigned Bank(uint32_t base) {
    switch (base) {
    case Memory::kMem1PhysicalBase:
    case Memory::kMem1CachedBase:
    case Memory::kMem1UncachedBase: return 0;
    case Memory::kMem2PhysicalBase:
    case Memory::kMem2CachedBase:
    case Memory::kMem2UncachedBase: return 1;
    default: throw std::invalid_argument("Invalid MEM1/MEM2 base");
    }
}

void UpdatePages() {
    using namespace MemoryInline;
    for (const auto& view : ram.views) {
        const auto bank = Bank(view.baseAddress);
        auto* data = ram.Data(bank);
        for (size_t offset = 0; offset < view.sizeBytes; offset += kPageSize) {
            const auto limit = std::min<size_t>(kPageSize, view.sizeBytes - offset);
            const auto address = view.baseAddress + offset;
            const auto page = address >> kPageShift;
            g_deferredReadCoveredPages[page] = 0;
            g_fullPageBias[page] = g_fullReadablePageBias[page] = g_fullWritablePageBias[page] = 0;
            g_pageTable[page] = {data + offset, uint32_t(limit)};
            // An unaligned scalar starting on the last byte can extend into
            // the next page. Keep the bounded path at each alias's end.
            if (view.sizeBytes - offset >= kPageSize + kMaxFastScalarSize - 1) {
                const auto bias = reinterpret_cast<uintptr_t>(data + offset) - address + 1;
                g_fullPageBias[page] = g_fullReadablePageBias[page] = bias;
                if (ram.textEnd && (bank || Memory::kMem1CachedBase + offset >= ram.textEnd))
                    g_fullWritablePageBias[page] = bias;
#ifdef WIICOMPILED_FASTMEM
                g_directAccess[page] = kDirectRead | (g_fullWritablePageBias[page] ? kDirectWrite : 0);
#endif
            }
        }
    }
    // Block all aliases, including direct stack pointers. A scalar starting
    // on the preceding page may straddle the first protected byte.
    for (const auto& write : ram.pending) {
        for (const auto& view : ram.views) {
            const auto base = view.baseAddress & 0x3FFFFFFFu;
            if (write.address < base || write.end - base > view.sizeBytes) continue;
            const auto first = (view.baseAddress + (write.address - base)) >> kPageShift;
            const auto last = (view.baseAddress + (write.end - 1 - base)) >> kPageShift;
            const bool straddles = write.address - base >= kPageSize &&
                                   (write.address & kPageMask) < kMaxFastScalarSize - 1;
            if (straddles)
                g_fullPageBias[first-1] = g_fullReadablePageBias[first-1] = g_fullWritablePageBias[first-1] = 0;
#ifdef WIICOMPILED_FASTMEM
            std::fill(g_directAccess + first - straddles, g_directAccess + last + 1, 0);
#endif
            for (auto page = first; page <= last; ++page) {
                g_pageTable[page] = {};
                g_fullPageBias[page] = g_fullReadablePageBias[page] = g_fullWritablePageBias[page] = 0;
                g_deferredReadCoveredPages[page] = 1;
            }
        }
    }
}

void FlushWrites(uint32_t access = 0, uint32_t length = 0) {
    const auto start = std::chrono::steady_clock::now();
    const uint64_t limit = uint64_t(access) + length;
    // A producer writes its entire destination. Include every older copy that
    // could otherwise overwrite those bytes later, transitively. Newer copies
    // outside the access can stay pending. A capacity flush drains everything.
    std::array<bool, MaxPendingWrites> needed{};
    for (size_t i = ram.pending.size(); i-- > 0;) {
        const auto& w = ram.pending[i];
        needed[i] = !length || w.Overlaps(access, limit);
        for (size_t j = i + 1; !needed[i] && j < ram.pending.size(); ++j)
            needed[i] = needed[j] && w.Overlaps(ram.pending[j].address, ram.pending[j].end);
    }
    if (ram.profileWrites) {
        // Allocate before any producer runs. A failed producer can be retried,
        // but a successful one must never be replayed for a diagnostic failure.
        ram.events.reserve(ram.events.size() + ram.pending.size());
        ++ram.batch;
    }
    const auto retire = [&] {
        ram.writebacks.copies += std::erase_if(ram.pending, [](const auto& w) { return !w.produce; });
        ram.writebacks.elapsedNs += std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count();
        UpdatePages();
    };
    try {
        for (size_t i = 0; i < ram.pending.size(); ++i) {
            if (!needed[i]) continue;
            auto& w = ram.pending[i];
            using Clock = std::chrono::steady_clock;
            const auto before = ram.profileWrites ? Clock::now() : Clock::time_point{};
            w.produce({w.destination, w.end - w.address});
            if (ram.profileWrites) {
                const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-before);
                ram.events.push_back({ram.batch, uint64_t(ns.count()), access, length, w.address,
                                      w.end - w.address, w.xfb, length && w.Overlaps(access, limit)});
            }
            w.produce = nullptr; // Completed entries need not form a prefix.
        }
    } catch (...) {
        // A retry must never replay a completed producer over intervening CPU writes.
        retire();
        throw;
    }
    retire();
}

uint8_t* Resolve(uint32_t address, size_t length, bool access = true) {
    if (!length) return nullptr;
    if (auto* ptr = MemoryInline::GetPointerFast(address, length)) return ptr;
    // An access may straddle two pages but must fit a single alias.
    for (const auto& view : ram.views) {
        if (address < view.baseAddress) continue;
        const size_t offset = address - view.baseAddress;
        if (offset < view.sizeBytes && length <= view.sizeBytes - offset) {
            if (access) MemoryInline::ResolveDeferredReads(address, length);
            return ram.Data(Bank(view.baseAddress)) + offset;
        }
    }
    return nullptr;
}

template<class T> T ReadRam(uint32_t address) {
    T value;
    std::memcpy(&value, Memory::GetPointer(address, sizeof(T)), sizeof(T));
    return MemoryInline::MaybeByteSwap(value);
}

template<class T> void WriteRam(uint32_t address, T value) {
    value = MemoryInline::MaybeByteSwap(value);
    std::memcpy(Memory::GetPointer(address, sizeof(T)), &value, sizeof(T));
}
}

namespace key::runtime {
WritebackStats DeferredWriteStats() { return ram.writebacks; }
void EnableWritebackProfiling(bool enabled) {
    ram.profileWrites = enabled;
    ram.events.clear();
}
std::vector<WritebackEvent> TakeWritebackEvents() {
    std::vector<WritebackEvent> events;
    events.swap(ram.events);
    return events;
}

Memory::Config RamConfig(size_t mem1, size_t mem2) {
    Memory::Config config;
    if (mem1) {
        config.regions.push_back({"MEM1_PHYS", Memory::kMem1PhysicalBase, mem1});
        config.regions.push_back({"MEM1", Memory::kMem1CachedBase, mem1});
        config.regions.push_back({"MEM1_UNCACHED", Memory::kMem1UncachedBase, mem1});
    }
    if (mem2) {
        config.regions.push_back({"MEM2_PHYS", Memory::kMem2PhysicalBase, mem2});
        config.regions.push_back({"MEM2", Memory::kMem2CachedBase, mem2});
        config.regions.push_back({"MEM2_UNCACHED", Memory::kMem2UncachedBase, mem2});
    }
    return config;
}

void EnableDolDataWrites(uint32_t textEnd) {
    if (textEnd <= Memory::kMem1CachedBase || textEnd > Memory::kMem1CachedBase + Memory::kMem1Size)
        throw std::invalid_argument("Invalid DOL text limit");
    ram.textEnd = textEnd;
    UpdatePages();
}

void DeferRamWrite(uint32_t physical, uint32_t length,
                   std::function<void(std::span<uint8_t>)> produce, bool xfb) {
    auto* dst = Resolve(physical, length, false);
    if (physical >= 0x14000000 || !dst || !produce)
        throw std::invalid_argument("Invalid deferred RAM write");
    const auto end = physical + length;
    // A complete replacement makes the previous snapshot unnecessary.
    std::erase_if(ram.pending, [&](const auto& w) { return physical <= w.address && w.end <= end; });
    if (ram.pending.size() >= MaxPendingWrites) FlushWrites();
    ram.pending.push_back({physical, end, dst, std::move(produce), xfb});
    UpdatePages();
}

uint8_t* ResolveGuestRam(uint32_t address, uint32_t length) {
    return Resolve(address, length);
}

std::span<const uint8_t> GuestRamPage(uint32_t address) {
    const auto& page = MemoryInline::g_pageTable[address >> MemoryInline::kPageShift];
    const auto offset = address & MemoryInline::kPageMask;
    if (!page.base || offset >= page.limit) return {};
    return {page.base + offset, page.limit - offset};
}
}

Memory::Config Memory::Config::WiiDefaults() {
    return key::runtime::RamConfig(kMem1Size, kMem2Size);
}

void Memory::Init(size_t mem1Size) { Init(key::runtime::RamConfig(mem1Size, 0)); }

void Memory::Init(const Config& config) {
    using namespace MemoryInline;
    Ram next;
    std::array<size_t, 2> sizes{};
    for (const auto& view : config.regions) {
        const auto bank = Bank(view.baseAddress);
        if (!view.sizeBytes || view.sizeBytes > (bank ? kMem2Size : kMem1Size) ||
            (sizes[bank] && sizes[bank] != view.sizeBytes) ||
            std::ranges::any_of(next.views, [&](const auto& v) { return v.baseAddress == view.baseAddress; }))
            throw std::invalid_argument("Invalid RAM size or duplicate alias");
        sizes[bank] = view.sizeBytes;
        next.views.push_back(view);
    }
#ifdef WIICOMPILED_FASTMEM
    auto ordered = next.views;
    std::ranges::sort(ordered, {}, &RegionConfig::baseAddress);
    // The fixed address cannot be owned twice. Publish only after all views
    // succeed. A failed OS call leaves no stale page pointers or reservation.
    Reset();
    if (!ordered.empty()) {
        next.mapping = std::make_unique<key::runtime::FastmemMapping>();
        for (const auto& view : ordered)
            next.mapping->Map(Bank(view.baseAddress), view.baseAddress, view.sizeBytes);
    }
#else
    for (size_t i = 0; i < sizes.size(); ++i) next.banks[i].resize(sizes[i]);
    Reset();
#endif
    ram = std::move(next);
    UpdatePages();
}

void Memory::Reset() {
#ifdef WIICOMPILED_FASTMEM
    std::ranges::fill(MemoryInline::g_directAccess, 0);
#endif
    std::ranges::fill(MemoryInline::g_pageTable, MemoryInline::PageEntry{});
    std::ranges::fill(MemoryInline::g_fullPageBias, 0);
    std::ranges::fill(MemoryInline::g_fullReadablePageBias, 0);
    std::ranges::fill(MemoryInline::g_fullWritablePageBias, 0);
    std::ranges::fill(MemoryInline::g_deferredReadCoveredPages, 0);
    ram = {};
}

std::vector<Memory::RegionConfig> Memory::DescribeRegions() { return ram.views; }

Memory::AccessViolation::AccessViolation(uint32_t address, size_t length, std::string_view reason)
    : std::runtime_error(std::format("{} at 0x{:08X} ({} bytes, guest 0x{:08X})", reason,
          address, length, RecompMod::g_currentTranslatedExecutionAddress)),
      address_(address), length_(length), reason_(reason) {}

bool Memory::Contains(uint32_t address, size_t length) { return Resolve(address, length, false) != nullptr; }
uint8_t* Memory::GetPointer(uint32_t address) { return GetPointer(address, 1); }
uint8_t* Memory::GetPointer(uint32_t address, size_t length) {
    if (auto* data = Resolve(address, length)) return data;
    throw AccessViolation(address, length, MemoryInline::IsMmioAddress(address)
        ? "Unsupported MMIO access" : "Unmapped guest RAM");
}

namespace MemoryInline {
uint8_t Read8Slow(uint32_t a) { return ReadRam<uint8_t>(a); }

uint16_t Read16Slow(uint32_t a) {
    uint16_t value;
    if (IsMmioAddress(a) && key::runtime::MmioRead16(a, value))
        return value;
    return ReadRam<uint16_t>(a);
}

uint32_t Read32Slow(uint32_t a) {
    uint32_t value;
    if (IsMmioAddress(a) && key::runtime::MmioRead32(a, value)) return value;
    return ReadRam<uint32_t>(a);
}

uint64_t Read64Slow(uint32_t a) { return ReadRam<uint64_t>(a); }
float ReadFloat32Slow(uint32_t a) { return std::bit_cast<float>(ReadRam<uint32_t>(a)); }
double ReadFloat64Slow(uint32_t a) { return std::bit_cast<double>(ReadRam<uint64_t>(a)); }

void Write8Slow(uint32_t a, uint8_t v) {
    if (IsGpuFifoAddress(a)) return GX_HLE_FIFO_Write8(v);
    WriteRam(a, v);
}

void Write16Slow(uint32_t a, uint16_t v) {
    if (IsGpuFifoAddress(a)) return GX_HLE_FIFO_Write16(v);
    if (IsMmioAddress(a) && key::runtime::MmioWrite16(a, v)) return;
    WriteRam(a, v);
}

void Write32Slow(uint32_t a, uint32_t v) {
    if (IsGpuFifoAddress(a)) return GX_HLE_FIFO_Write32(v);
    if (IsMmioAddress(a) && key::runtime::MmioWrite32(a, v)) return;
    WriteRam(a, v);
}

void Write64Slow(uint32_t a, uint64_t v) {
    if (IsGpuFifoAddress(a)) {
        GX_HLE_FIFO_Write32(uint32_t(v >> 32));
        GX_HLE_FIFO_Write32(uint32_t(v));
        return;
    }
    WriteRam(a, v);
}

void WriteFloat32Slow(uint32_t a, double v) {
    const auto bits = ConvertPpcDoubleToSingleBits(v);
    if (IsGpuFifoAddress(a)) return GX_HLE_FIFO_WriteFloat(std::bit_cast<float>(bits));
    WriteRam(a, bits);
}

void WriteFloat64Slow(uint32_t a, double v) {
    Write64Slow(a, std::bit_cast<uint64_t>(v));
}

// A generated range can fail resolution (including MMIO). Fall back through
// the same scalar ABI as an ordinary translated load or store.
template<class T> T ReadResolvedFallback(uint32_t a) {
    if constexpr (sizeof(T) == 1) return Memory::Read8(a);
    else if constexpr (sizeof(T) == 2) return Memory::Read16(a);
    else if constexpr (sizeof(T) == 4) return Memory::Read32(a);
    else return Memory::Read64(a);
}
template<class T> void WriteResolvedFallback(uint32_t a, T v) { WriteGuestScalar(a, v); }
template uint8_t ReadResolvedFallback<uint8_t>(uint32_t);
template uint16_t ReadResolvedFallback<uint16_t>(uint32_t);
template uint32_t ReadResolvedFallback<uint32_t>(uint32_t);
template uint64_t ReadResolvedFallback<uint64_t>(uint32_t);
template void WriteResolvedFallback<uint8_t>(uint32_t, uint8_t);
template void WriteResolvedFallback<uint16_t>(uint32_t, uint16_t);
template void WriteResolvedFallback<uint32_t>(uint32_t, uint32_t);
template void WriteResolvedFallback<uint64_t>(uint32_t, uint64_t);
double ReadResolvedFallbackFloat32(uint32_t a) { return PpcWidenSingleBitsInline(Memory::Read32(a)); }
double ReadResolvedFallbackFloat64(uint32_t a) { return Memory::ReadFloat64(a); }
void WriteResolvedFallbackFloat32(uint32_t a, double v) { Memory::WriteFloat32(a, v); }
void WriteResolvedFallbackFloat64(uint32_t a, double v) { Memory::WriteFloat64(a, v); }

bool ResolveDeferredReads(uint32_t address, size_t length) {
    if (!length || ram.pending.empty()) return false;
    const auto physical = address & 0x3FFFFFFFu;
    const auto last = physical + std::min<size_t>(length-1, UINT32_MAX-physical);
    constexpr uint32_t mask = GuestFlat::kGuestPageSize - 1;
    bool coarse = false, edge = false;
    for (const auto& w : ram.pending) {
        if (physical < w.end && last >= w.address) {
            // Classify the first overlapping byte in FIFO order, once per flush.
            const auto page = std::max(physical, w.address) & ~mask;
            if (page >= w.address && page + mask < w.end) ++ram.writebacks.fullHits;
            else ++ram.writebacks.edgeHits;
            FlushWrites(physical, uint32_t(last - physical + 1));
            return true;
        }
        edge |= (physical & ~mask) < w.end && (last | mask) >= w.address;
        coarse |= (physical & ~kPageMask) < w.end && (last | kPageMask) >= w.address;
    }
    if (edge) ++ram.writebacks.edgeMisses;
    else if (coarse) ++ram.writebacks.coarseMisses;
    return false;
}
}
