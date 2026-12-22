// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "guest_abi/memory.h"
#include <functional>
#include <span>
#include <vector>

namespace key::runtime {
// Physical, cached and uncached views share the bytes of each RAM bank.
// Sizes can be reduced for synthetic workloads. Zero omits the bank.
Memory::Config RamConfig(size_t mem1Bytes, size_t mem2Bytes);

// RAM-only resolver for the FIFO transport and recorder. Never touches MMIO.
// Reacquire after guest execution or a deferred write to the same range.
uint8_t* ResolveGuestRam(uint32_t address, uint32_t length);

// Borrow the readable suffix of one mapped page for a single GX draw.
// Empty for deferred/unmapped pages. Use ResolveGuestRam for exact fallback.
std::span<const uint8_t> GuestRamPage(uint32_t address);

// Only the fixed DOL has executable sections. Its text is entirely in MEM1.
void EnableDolDataWrites(uint32_t textEnd);

// Single-threaded guest. The producer must fill the entire destination
// without re-entering guest memory. Aliased reads and writes materialize
// overlapping destinations and their earlier dependencies in FIFO order.
void DeferRamWrite(uint32_t physical, uint32_t length,
                   std::function<void(std::span<uint8_t>)> produce, bool xfb = false);
// Optional per-producer diagnostics. A zero access length denotes a queue flush.
struct WritebackEvent {
    uint64_t batch, elapsedNs;
    uint32_t access, length, destination, bytes;
    bool xfb, overlaps;
};
void EnableWritebackProfiling(bool enabled);
std::vector<WritebackEvent> TakeWritebackEvents();
struct WritebackStats {
    uint64_t copies{}, elapsedNs{};
    // Exact RAM checks that missed the bytes, split by 4 KiB edge vs coarse page.
    uint64_t edgeMisses{}, coarseMisses{};
    uint64_t fullHits{}, edgeHits{};
};
WritebackStats DeferredWriteStats();
}
