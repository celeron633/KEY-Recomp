// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace key::gx {
// BP image descriptor. Memory and palette bytes are in guest order.
struct TextureImage {
    uint32_t width, height, format, bytes;
    static TextureImage Decode(uint32_t image);
    std::vector<uint8_t> Rgba(std::span<const uint8_t> data,
                              std::span<const uint8_t> palette = {}, uint32_t paletteFormat = 0) const;
};
}
