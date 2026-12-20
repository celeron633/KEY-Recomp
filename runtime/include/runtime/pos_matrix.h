// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
struct CpuContext;

namespace key::runtime {
// False leaves the FIFO and context untouched for the translated fallback.
bool TryLoadPositionMatrix(CpuContext* cpu);
struct MatrixStats {
    uint64_t fast{}, fallback{};
};
MatrixStats PositionMatrixStats();
}
