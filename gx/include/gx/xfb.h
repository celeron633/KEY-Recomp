// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace key::gx {
struct XfbCopy {
    uint32_t address, width, height, stride, bytes;
    static XfbCopy Decode(const std::array<uint32_t, 256>& bp, uint32_t control);
};
struct TextureCopy {
    uint32_t address, format, x, y, sourceWidth, sourceHeight, width, height;
    uint32_t rowBytes, stride, rows, bytes;
    static TextureCopy Decode(const std::array<uint32_t,256>& bp, uint32_t control, bool depth);
    // Convert linear RGBA8 to 4x4 RGB565 or RGBA8 tiles. Leave row padding intact.
    void WriteColor(std::span<const uint8_t> efb, uint32_t efbWidth, uint32_t efbHeight,
                    bool hasAlpha, std::span<uint8_t> destination) const;
};
// Converts native GX RGBA8 readback (4x4 AR/GB tiles) to linear YUYV.
// Coefficients and normalization follow Dolphin's hardware-tested XFB encoder.
std::vector<uint8_t> EncodeXfb(const XfbCopy& copy, std::span<const uint8_t> tiledRgba8);
std::vector<uint8_t> EncodeLinearXfb(const XfbCopy& copy, std::span<const uint8_t> rgba8);
}
