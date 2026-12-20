// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/command_processor.h"
#include <memory>
#include <vector>

namespace key::gx {
enum class Adapter { Hardware, Warp };
struct ScreenVertex {
    float x, y;
    std::array<uint8_t,4> rgba;
    float s, t;
};

// The synthetic triangle path and the game display processor share a render
// target. AttachWindow adds an optional DXGI presentation surface.
class D3D11Renderer {
public:
    D3D11Renderer(uint32_t width, uint32_t height, Adapter adapter = Adapter::Hardware);
    ~D3D11Renderer();
    uint32_t Width() const;
    uint32_t Height() const;
    void Clear(const std::array<float,4>& color);
    void Submit(std::span<const uint8_t> packet, const VertexLayout& layout);
    void DrawQuad(const std::array<ScreenVertex,4>& vertices, uint32_t textureWidth,
                  uint32_t textureHeight, std::span<const uint8_t> rgba);
    void AttachWindow(void* hwnd);
    void Present();
    std::vector<uint8_t> ReadRgba8();
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
