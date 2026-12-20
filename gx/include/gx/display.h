// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/d3d11_renderer.h"
#include "gx/xfb.h"
#include <string>
#include <unordered_map>

namespace key::gx {
// FIFO state persists across bursts. Events are synchronous with FIFO dispatch.
class Display {
public:
    struct Callbacks {
        GxStream::Resolve read;
        std::function<void(const XfbCopy&, std::span<const uint8_t>)> copy;
        std::function<void(uint16_t, bool)> token;
        std::function<void()> finish;
        std::function<std::span<uint8_t>(uint32_t, uint32_t)> textureDestination;
    };
    Display(D3D11Renderer& renderer, Callbacks callbacks);
    void Submit(std::span<const uint8_t> packet, const VertexLayout& layout);
    // Format only on failure, while the FIFO consumer still owns the state.
    std::string DescribeState() const;
    std::vector<uint8_t> TakeLastFrame();
private:
    void WriteBp(uint32_t word);
    void CopyEfb(uint32_t control);
    void Draw(std::span<const uint8_t> packet, const VertexLayout& layout);
    std::span<const uint8_t> Array(unsigned slot, unsigned index, unsigned size) const;
    std::shared_ptr<GpuTexture> Texture(unsigned slot);
    struct CachedImage {
        uint32_t image{}, palette{};
        std::vector<uint8_t> source, colors;
        std::shared_ptr<GpuTexture> texture;
    };
    D3D11Renderer& renderer_;
    Callbacks callbacks_;
    std::array<uint32_t,256> bp_{};
    std::array<uint32_t,256> cp_{};
    std::array<uint32_t,0x1058> xf_{};
    std::array<uint32_t,16> tev_{};
    std::vector<uint8_t> palette_, valid_;
    std::vector<uint8_t> lastFrame_;
    std::unordered_map<uint32_t,CachedImage> images_;
    size_t cachedBytes_{};
};
}
