// SPDX-License-Identifier: GPL-3.0-only
// Adapted from kirby-epic-yarn-recomp, see runtime/NOTICE.
#include "runtime/pos_matrix.h"
#include "runtime/gx_fifo.h"
#include "guest_abi/guest_abi.h"
#include <array>

namespace key::runtime {
namespace { MatrixStats stats; }
MatrixStats PositionMatrixStats() { return stats; }

bool TryLoadPositionMatrix(CpuContext* cpu) {
    const auto source = cpu->gpr[3];
    if (cpu->gqr[0] || !Memory::Contains(source, 48)) {
        ++stats.fallback;
        return false;
    }
    const uint32_t command = (cpu->gpr[4] << 2) | 0x000B0000;
    const std::array<uint8_t,5> header{0x10, uint8_t(command >> 24), uint8_t(command >> 16),
                                       uint8_t(command >> 8), uint8_t(command)};
    auto& fifo = GraphicsFifo();
    fifo.Gather(header);

    // The header may finish a burst that writes the source, including a
    // deferred EFB copy. Resolve only now, then load all pairs before stores.
    const auto* data = Memory::GetPointer(source, 48);
    std::array<double,6> pairs;
    std::array<uint8_t,48> payload;
    for (unsigned i = 0; i < pairs.size(); ++i) {
        pairs[i] = PpcLoadPairPsqFloatFromHostInline(data + 8*i);
        PpcStorePairPsqFloatToHostInline(payload.data() + 8*i, pairs[i]);
    }
    fifo.Gather(payload);
    // Match the translated return boundary. The paired stores can flush
    // subnormals even though the original FPR lanes retain their values.
    cpu->gpr[0] = command;
    cpu->gpr[4] = 0xCC008000;
    cpu->gpr[5] = 0xCC010000;
    for (unsigned i = 0; i < pairs.size(); ++i) cpu->fpr[5-i].d = pairs[i];
    ++stats.fast;
    return true;
}
}
