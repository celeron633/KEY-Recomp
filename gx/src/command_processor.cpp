// SPDX-License-Identifier: GPL-3.0-only
#include "KEYGX/command_processor.h"
#include <bit>
#include <stdexcept>
#include <utility>

namespace KEYGX {
namespace {
uint32_t FieldSize(uint32_t mode, uint32_t type, uint32_t components,
                   bool color = false, bool tripleIndex = false) {
    switch (mode & 3) {
    case 0: return 0;
    case 2: return tripleIndex ? 3 : 1;
    case 3: return tripleIndex ? 6 : 2;
    }
    constexpr uint8_t colors[]{2,3,4,2,3,4};
    constexpr uint8_t scalars[]{1,1,2,2,4};
    type &= 7;
    if (color && type < std::size(colors)) return colors[type];
    if (!color && type < std::size(scalars)) return components * scalars[type];
    throw std::runtime_error("Unsupported GX direct vertex type");
}
}

uint32_t VertexLayout::Stride() const {
    uint32_t size = std::popcount(low & 0x1FFu); // direct matrix indices
    size += FieldSize(low >> 9, a >> 1, 2 + (a & 1));
    size += FieldSize(low >> 11, a >> 10, (a & 0x200) ? 9 : 3, false, (a & 0x80000200u) == 0x80000200u);
    size += FieldSize(low >> 13, a >> 14, 1, true);
    size += FieldSize(low >> 15, a >> 18, 1, true);
    // VAT B ends midway through TEX4. Only count and format affect the stride.
    const uint32_t tex[]{a >> 21, b, b >> 9, b >> 18, b >> 27, c >> 5, c >> 14, c >> 23};
    for (unsigned i = 0; i < 8; ++i)
        size += FieldSize(high >> (2*i), tex[i] >> 1, 1 + (tex[i] & 1));
    return size;
}

CommandProcessor::CommandProcessor(GxStream::Resolve resolve, Sink sink)
    : sink_(std::move(sink)),
      stream_([this](auto packet) { Dispatch(packet); },
              [this](uint8_t slot) { return Layout(slot).Stride(); },
              std::move(resolve)) {
    if (!sink_) throw std::invalid_argument("Missing KEYGX packet sink");
}

VertexLayout CommandProcessor::Layout(unsigned slot) const {
    return {cp_[0x50], cp_[0x60], cp_[0x70 + slot], cp_[0x80 + slot], cp_[0x90 + slot]};
}

void CommandProcessor::Dispatch(std::span<const uint8_t> packet) {
    const uint8_t op = packet[0];
    if (op == 0x08) cp_[packet[1]] = GxBig32(packet.data() + 2);
    sink_(packet, Layout(op & 7));
    ++stats_.opcode[op];
    stats_.bytes += packet.size();
    if (op == 0x08) ++stats_.cp[packet[1]];
    if (op == 0x61) ++stats_.bp[packet[1]];
    if (op == 0x10) stats_.xfWords += (packet.size() - 5) / 4;
    if (op >= 0x20 && op <= 0x38) ++stats_.indexedLoads;
    if (op >= 0x80) {
        ++stats_.draws;
        ++stats_.vat[op & 7];
        stats_.vertices += (uint32_t(packet[1]) << 8) | packet[2];
    }
}
}
