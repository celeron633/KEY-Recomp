// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "KEYGX/command_processor.h"
#include <memory>
#include <vector>

namespace KEYGX {
enum class Adapter { Hardware, Warp };

// Offscreen target. The first supported draw is an untextured triangle list
// with clip-space XY (F32) and direct RGBA8. Other drawing states fail closed.
class D3D11Renderer {
public:
    D3D11Renderer(uint32_t width, uint32_t height, Adapter adapter = Adapter::Hardware);
    ~D3D11Renderer();
    void Clear(const std::array<float,4>& color);
    void Submit(std::span<const uint8_t> packet, const VertexLayout& layout);
    std::vector<uint8_t> ReadRgba8();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
