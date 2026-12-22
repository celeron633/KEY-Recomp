// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <map>

namespace key::gx {
// Reset at the XFB boundary, after the last batch has been submitted.
struct DrawProfile {
    using Duration = std::chrono::steady_clock::duration;
    Duration state{}, texture{}, decode{}, upload{}, vertices{}, batch{}, bind{}, submit{};
    uint64_t bpWrites{}, bpChanges{}, cpWrites{}, cpChanges{}, xfWords{}, xfChanges{};
    uint64_t textureRequests{}, sourceReads{}, sourceBytes{}, snapshotHits{};
    uint64_t composites{}, compositeHits{}, tailChanges{}, gpuBaseComposites{};
    uint64_t preparations{}, binds{}, indirectBinds{}, vertexBytes{}, indexBytes{};
    // Primitive, VCD low/high, VAT A/B/C, active TEV stages.
    struct Counts { uint64_t packets{}, vertices{}, expanded{}; };
    std::map<std::array<uint32_t,7>, Counts> layouts;
};
}
