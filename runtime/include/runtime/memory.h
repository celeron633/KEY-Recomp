// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "guest_abi/memory.h"

namespace key::runtime {
// Physical, cached and uncached views share the bytes of each RAM bank.
// Sizes can be reduced for synthetic workloads. Zero omits the bank.
Memory::Config RamConfig(size_t mem1Bytes, size_t mem2Bytes);

// RAM-only resolver for the FIFO transport and recorder. Never touches MMIO.
// Returned pointers expire on Memory::Reset or the next successful Init.
uint8_t* ResolveGuestRam(uint32_t address, uint32_t length) noexcept;
}
