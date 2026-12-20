// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "KEYGX/gx_stream.h"
#include <array>

namespace KEYGX {
struct VertexLayout {
    uint32_t low{}, high{}, a{}, b{}, c{};
    uint32_t Stride() const;
};

struct Counters {
    std::array<uint64_t, 256> opcode{}, cp{}, bp{};
    std::array<uint64_t, 8> vat{};
    uint64_t draws{}, vertices{}, xfWords{}, indexedLoads{}, bytes{};
};

// The sink sees expanded packets in FIFO order. The packet span expires on return.
class CommandProcessor {
public:
    using Sink = std::function<void(std::span<const uint8_t>, const VertexLayout&)>;
    explicit CommandProcessor(GxStream::Resolve resolve, Sink sink);
    CommandProcessor(const CommandProcessor&) = delete;
    CommandProcessor& operator=(const CommandProcessor&) = delete;
    void Feed(std::span<const uint8_t> bytes) { stream_.Feed(bytes); }
    const GxStream& Stream() const { return stream_; }
    const Counters& Stats() const { return stats_; }
private:
    VertexLayout Layout(unsigned slot) const;
    void Dispatch(std::span<const uint8_t> packet);
    std::array<uint32_t, 256> cp_{};
    Counters stats_{};
    Sink sink_;
    GxStream stream_;
};
}
