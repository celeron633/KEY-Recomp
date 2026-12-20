// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/d3d11_renderer.h"
#include "gx/xfb.h"

namespace key::gx {
// Direct, orthographic startup quads. Events are synchronous with FIFO dispatch.
class Display {
public:
    struct Callbacks {
        GxStream::Resolve read;
        std::function<void(const XfbCopy&, std::span<const uint8_t>)> copy;
        std::function<void(uint16_t, bool)> token;
        std::function<void()> finish;
    };
    Display(D3D11Renderer& renderer, Callbacks callbacks);
    void Submit(std::span<const uint8_t> packet, const VertexLayout& layout);
private:
    void WriteBp(uint32_t word);
    void Draw(std::span<const uint8_t> packet, const VertexLayout& layout);
    D3D11Renderer& renderer_;
    Callbacks callbacks_;
    std::array<uint32_t,256> bp_{};
    std::array<uint32_t,0x1058> xf_{};
    std::array<uint32_t,8> tev_{};
};
}
