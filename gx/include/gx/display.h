// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/d3d11_renderer.h"
#include "gx/xfb.h"
#include <list>
#include <string>
#include <unordered_map>

namespace key::gx {
// FIFO state persists across bursts. Events are synchronous with FIFO dispatch.
class Display {
public:
    using Writeback = std::function<void(std::span<uint8_t>)>;
    struct Callbacks {
        GxStream::Resolve read;
        std::function<void(const XfbCopy&, std::span<const uint8_t>)> copy;
        std::function<void(uint16_t, bool)> token;
        std::function<void()> finish;
        std::function<std::span<uint8_t>(uint32_t, uint32_t)> textureDestination;
        // Optional. Retain the producer only until the RAM range is accessed
        // or replaced. An accepted XFB emits copy with an empty pixel span.
        std::function<bool(uint32_t, uint32_t, bool isXfb, Writeback)> defer;
        // Optional contiguous view starting at an array base. Valid only
        // during this packet. Uncovered fields still go through read().
        std::function<std::span<const uint8_t>(uint32_t)> arrayView;
        // Equal nonzero IDs guarantee unchanged texture RAM between calls.
        // Use a fresh ID whenever guest code can write. Zero disables reuse.
        std::function<uint64_t()> textureEpoch;
        // Optional host projection adjustment after expansion, before probes and motion.
        // Arguments are primitive, first TEV texture dimensions (zero if absent), vertices.
        // Return the horizontal clipping limit in NDC (1 for the entire target).
        std::function<float(unsigned, unsigned, unsigned, std::span<ScreenVertex>)> adjustProjection;
        // Transformed packet before DX11 batching. The span expires on return.
        std::function<void(const Display&, unsigned, std::span<const ScreenVertex>, unsigned)> observeDraw;
        std::function<std::span<const MotionVertex>(std::span<const ScreenVertex>)> motion;
    };
    Display(D3D11Renderer& renderer, Callbacks callbacks);
    Display(const Display&) = delete;
    Display& operator=(const Display&) = delete;
    static constexpr bool SupportsDescriptor(const VertexLayout& layout) {
        // Require a position and at most one color. VAT formats are checked separately.
        return (layout.low & 0x600) && !(layout.low & 0x18000) && !(layout.high & ~0xFFFFu);
    }
    void Submit(std::span<const uint8_t> packet, const VertexLayout& layout);
    // Format on failure or explicit inspection, while the consumer owns the state.
    std::string DescribeState() const;
    std::vector<uint8_t> TakeLastFrame();
private:
    void WriteBp(uint32_t word);
    void WriteXf(unsigned start, std::span<const uint8_t> data, unsigned count);
    void CopyEfb(uint32_t control);
    // Returns whether any stage selects the second XF color channel.
    bool PrepareTev(GxDrawState& state, unsigned stages, unsigned generators);
    void Draw(std::span<const uint8_t> packet, const VertexLayout& layout);
    std::span<const uint8_t> Array(unsigned slot, unsigned index, unsigned size) const;
    std::shared_ptr<GpuTexture> Texture(unsigned slot);
    struct CachedImage {
        uint32_t image{}, palette{};
        uint64_t verifiedEpoch{};
        size_t bytes{};
        std::list<uint32_t>::iterator recency;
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
    std::shared_ptr<GpuTexture> lastSnapshot_;
    struct PendingTexture {
        TextureCopy copy;
        std::shared_ptr<GpuTexture> image;
        // Only used when the half-size copy is sampled as a full image.
        std::shared_ptr<GpuTexture> composite;
        uint64_t tailEpoch{};
        bool prefixOverwritten{};
    };
    void InvalidateCopies(uint32_t address, uint32_t bytes, bool half);
    std::weak_ptr<PendingTexture> pendingTexture_;
    std::weak_ptr<PendingTexture> fullTexture_;
    uint64_t copyEpoch_{};
    std::vector<ScreenVertex> vertexBuffer_;
    std::unordered_map<uint32_t,CachedImage> images_;
    std::list<uint32_t> recentImages_;
    size_t cachedBytes_{};
};
}
