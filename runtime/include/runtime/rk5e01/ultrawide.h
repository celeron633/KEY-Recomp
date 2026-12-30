// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/d3d11_renderer.h"
#include <algorithm>

struct CpuContext;

namespace key::runtime::rk5e01 {
struct Ultrawide {
    float scale = 1;
    float shift{};
    bool hud{}, positioned{}, demo{}, boot{};
    float previousShift{};
    bool NativeFrame() const { return demo || (boot && !positioned); }
    bool Gameplay() const { return scale < 1 && !demo; }
    void NextFrame();
    float CullShift() const;
    void EnemyBounds(const CpuContext& cpu);
    void CullBounds(const CpuContext& cpu);
    void WidenWoolBounds(uint32_t model) const;
    void ExpandBounds(uint32_t stack, uint32_t layer, bool drawing);
    float Project(unsigned primitive, unsigned textureWidth, unsigned textureHeight,
                  std::span<gx::ScreenVertex> vertices);
};
inline Ultrawide ultrawide;

// RK5E01 uses the 640x480 EFB anamorphically. Expand from the 16:9 view,
// including the differences between 21:9 panels, up to 3840x1600.
constexpr float HorizontalScale(unsigned width, unsigned height) {
    if (!width || !height) return 1;
    return std::clamp((16.f * height) / (9.f * width), 20.f/27, 1.f);
}
}
