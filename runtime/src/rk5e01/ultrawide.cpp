// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/rk5e01/ultrawide.h"
#include "runtime/memory.h"
#include "guest_abi/guest_abi.h"
#include <bit>
#include <cmath>

namespace key::runtime::rk5e01 {
void Ultrawide::ExpandBounds(uint32_t stack, uint32_t layer, bool drawing) {
    // BGST loader (80166258) and draw grid (80169AC8) use the same file
    // header but different layer layouts. Keep gameplay camera data intact.
    const auto read = [](uint32_t at) { return std::bit_cast<float>(Memory::Read32(at)); };
    const float width = read(stack+12), left = read(stack+20);
    if (!(width > 0) || !std::isfinite(width) || !std::isfinite(left)) return;
    const float wide = width/scale, extra = (wide-width)*.5f;
    float offset = 0;
    if (layer) {
        const float origin = read(layer + (drawing ? 260 : 16));
        const float density = read(layer + (drawing ? 280 : 56));
        const auto file = Memory::Read32(layer + (drawing ? 276 : 8));
        const auto header = Memory::Read32(file+4);
        const float pixels = float(Memory::Read32(header+8))*Memory::Read32(header+16);
        if (density > 0 && pixels > 0 && std::isfinite(origin)) {
            // At a map edge put the added space on the other side of the player.
            const float end = origin + pixels/density - wide;
            const float start = left-extra;
            offset = std::clamp(std::clamp(start,origin,std::max(origin,end))-start, -extra,extra);
        }
    }
    if (drawing && !positioned) {
        shift = 2*offset/width;
        positioned = true;
    }
    Memory::Write32(stack+20,std::bit_cast<uint32_t>(left-extra+offset));
    Memory::Write32(stack+12,std::bit_cast<uint32_t>(wide));
}

float Ultrawide::Project(unsigned primitive, unsigned textureWidth, unsigned textureHeight,
                         std::span<gx::ScreenVertex> vertices) {
    if (scale == 1) return 1;
    // Deep-Dive Deep distorts an already widened EFB copy with a grid of strips.
    if (primitive == 0x98 && textureWidth == 640 && textureHeight == 480) return 1;
    if (primitive == 0x80 && vertices.size() == 6) {
        const auto& a = vertices[0];
        const auto& b = vertices[2];
        const auto covers = [](float x, float y) {
            return std::min(x,y) <= -.999f && std::max(x,y) >= .999f;
        };
        if (covers(a.x,b.x) && covers(a.y,b.y)) {
            // The half-size scene composite precedes the HUD. Keep screen
            // effects full width, even when they are drawn after the HUD.
            if (textureWidth == 320 && textureHeight == 240) hud = true;
            if (textureWidth == 256 && textureHeight == 256 && std::abs(a.stq[0][0]-b.stq[0][0]) > 1) {
                const float center = (a.stq[0][0]+b.stq[0][0])*.5f;
                for (auto& v : vertices) v.stq[0][0] = center + (v.stq[0][0]-center)/scale;
            }
            return 1;
        }
    }
    for (auto& v : vertices) v.x = (v.x - (hud ? 0 : shift))*scale;
    return hud ? scale : 1;
}
}
