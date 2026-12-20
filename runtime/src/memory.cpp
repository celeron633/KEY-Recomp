// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/memory.h"
#include "runtime/gx_fifo.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <format>

namespace MemoryInline {
// The checked host uses bounded page entries. Biases and sparse tables stay
// empty until executable and deferred pages have a host implementation.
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
struct Ram {
    std::array<std::vector<uint8_t>, 2> banks;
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

uint8_t* Resolve(uint32_t address, size_t length) noexcept {
    if (!length) return nullptr;
    if (auto* ptr = MemoryInline::GetPointerFast(address, length)) return ptr;
    // An access may straddle two pages but must fit a single alias.
    for (const auto& view : ram.views) {
        if (address < view.baseAddress) continue;
        const size_t offset = address - view.baseAddress;
        if (offset < view.sizeBytes && length <= view.sizeBytes - offset)
            return ram.banks[Bank(view.baseAddress)].data() + offset;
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

uint8_t* ResolveGuestRam(uint32_t address, uint32_t length) noexcept {
    return Resolve(address, length);
}
}

Memory::Config Memory::Config::WiiDefaults() {
    return key::runtime::RamConfig(kMem1Size, kMem2Size);
}

void Memory::Init(size_t mem1Size) { Init(key::runtime::RamConfig(mem1Size, 0)); }

void Memory::Init(const Config& config) {
    using namespace MemoryInline;
    Ram next;
    for (const auto& view : config.regions) {
        const auto bank = Bank(view.baseAddress);
        auto& bytes = next.banks[bank];
        if (!view.sizeBytes || view.sizeBytes > (bank ? kMem2Size : kMem1Size) ||
            (!bytes.empty() && bytes.size() != view.sizeBytes) ||
            std::ranges::any_of(next.views, [&](const auto& v) { return v.baseAddress == view.baseAddress; }))
            throw std::invalid_argument("Invalid RAM size or duplicate alias");
        bytes.resize(view.sizeBytes);
        next.views.push_back(view);
    }
    Reset();
    ram = std::move(next);
    for (const auto& view : ram.views) {
        auto* data = ram.banks[Bank(view.baseAddress)].data();
        for (size_t offset = 0; offset < view.sizeBytes; offset += kPageSize) {
            const auto limit = std::min<size_t>(kPageSize, view.sizeBytes - offset);
            g_pageTable[(view.baseAddress + offset) >> kPageShift] = {data + offset, uint32_t(limit)};
        }
    }
}

void Memory::Reset() {
    std::ranges::fill(MemoryInline::g_pageTable, MemoryInline::PageEntry{});
    ram = {};
}

std::vector<Memory::RegionConfig> Memory::DescribeRegions() { return ram.views; }

Memory::AccessViolation::AccessViolation(uint32_t address, size_t length, std::string_view reason)
    : std::runtime_error(std::format("{} at 0x{:08X} ({} bytes, guest 0x{:08X})", reason,
          address, length, RecompMod::g_currentTranslatedExecutionAddress)),
      address_(address), length_(length), reason_(reason) {}

bool Memory::Contains(uint32_t address, size_t length) { return Resolve(address, length) != nullptr; }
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
    if (key::runtime::GraphicsFifo().Read16(a, value) || key::runtime::Pixels().Read16(a, value))
        return value;
    return ReadRam<uint16_t>(a);
}

uint32_t Read32Slow(uint32_t a) {
    uint32_t value;
    if (key::runtime::GraphicsFifo().Read32(a, value)) return value;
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
    if (key::runtime::GraphicsFifo().Write16(a, v) || key::runtime::Pixels().Write16(a, v)) return;
    WriteRam(a, v);
}

void Write32Slow(uint32_t a, uint32_t v) {
    if (IsGpuFifoAddress(a)) return GX_HLE_FIFO_Write32(v);
    if (key::runtime::GraphicsFifo().Write32(a, v)) return;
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

bool ResolveDeferredReads(uint32_t, size_t) {
    throw std::logic_error("Deferred guest reads are not supported");
}
}
