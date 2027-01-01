// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/command_processor.h"
#include <functional>
#include <memory>
#include <vector>

struct ID3D11DeviceContext;

namespace key::gx {
enum class Adapter { Hardware, Warp };
enum class DlssMode { Off, Quality, Balanced, Performance, Dlaa };
enum class DlssStatus { Off, Active, Unavailable, Paused, Failed, MotionDebug };
struct PresentationInfo {
    DlssStatus status{};
    DlssMode mode{};
    unsigned inputWidth{}, inputHeight{}, outputWidth{}, outputHeight{};
    bool geometry{}, fxaa{}, fsr1{};
};
enum class MotionMode { Off, Geometry, Debug };
// Current to previous UV, origin top left. Group 0 always means unknown.
struct MotionVertex { float du{}, dv{}, group{}; };
using MotionGroups = std::array<uint8_t,2048>;
struct RenderQuality {
    static constexpr std::array scales{1u, 2u, 3u, 4u, 5u, 6u, 8u};
    unsigned scale = 1, samples = 1;
    bool fxaa = false;
    bool operator==(const RenderQuality&) const = default;
    constexpr bool Valid() const {
        for (auto s : scales)
            if (s == scale) return samples == 1 || samples == 4;
        return false;
    }
};
inline constexpr unsigned MaxTevStages = 8;
inline constexpr unsigned MaxIndirectStages = 4;
struct ScreenVertex {
    float x, y;
    std::array<uint8_t,4> rgba;
    float z;
    // Per TEV stage for direct draws, per generator for indirect draws.
    std::array<std::array<float,3>,MaxTevStages> stq;
    std::array<uint8_t,4> rgba1{};
};

struct GpuTexture;
struct DrawProfile;
struct RendererStats {
    uint64_t draws{}, uploads{}, uploadBytes{};
    uint64_t dlssFrames{}, dlaaFrames{}; // DLAA is a subset of successful Streamline frames.
    uint64_t presentations{};
};
enum class CullMode : uint32_t { None, Back, Front, All };
enum class TriangleTopology { List, Strip, Fan };
struct alignas(16) TevParameters {
    std::array<std::array<float,4>,4> registers{};
    std::array<std::array<float,4>,MaxTevStages> constants{};
    // Color equation, alpha equation, texture coordinate, raster selector + 1 (0 disables).
    std::array<std::array<uint32_t,4>,MaxTevStages> stages{};
    uint32_t alphaTest = 0x3F0000;
    // Four RGBA maps, two bits per output component. 0xE4 preserves RGBA.
    uint32_t swapTables = 0xE4E4E4E4;
};
// Only indirect draws need a second pixel constant buffer and source maps.
struct alignas(16) IndirectParameters {
    // Command, reserved, direct image width and height.
    std::array<std::array<uint32_t,4>,MaxTevStages> stages{};
    // Coordinate, packed S/T shifts, source image width and height.
    std::array<std::array<uint32_t,4>,MaxIndirectStages> sources{};
    std::array<std::array<int32_t,4>,6> matrices{}; // Two rows per matrix, w = right shift.
    std::array<uint32_t,8> scales{}; // S and T scale minus one, 16 bits each.
    bool operator==(const IndirectParameters&) const = default;
};
struct IndirectState {
    IndirectParameters params;
    std::array<std::shared_ptr<GpuTexture>,MaxIndirectStages> images;
    std::array<uint32_t,MaxIndirectStages> modes{};
    bool operator==(const IndirectState&) const = default;
};
struct GxDrawState {
    TevParameters tev;
    std::array<std::shared_ptr<GpuTexture>,MaxTevStages> images;
    std::array<uint32_t,MaxTevStages> modes{};
    std::shared_ptr<const IndirectState> indirect;
    uint32_t blend{}, depth{};
    CullMode cull = CullMode::None;
    // Horizontal clipping in NDC, symmetric about the screen center.
    float clipX = 1;
};

// The synthetic triangle path and the game display processor share a render
// target. AttachWindow adds an optional DXGI presentation surface.
class D3D11Renderer {
public:
    D3D11Renderer(uint32_t width, uint32_t height, Adapter adapter = Adapter::Hardware,
                  RenderQuality quality = {}, MotionMode motion = MotionMode::Off);
    ~D3D11Renderer();
    // GX coordinates and CPU readback always use native dimensions.
    uint32_t Width() const;
    uint32_t Height() const;
    RendererStats Stats() const;
    // Optional single-threaded diagnostics. Detach before destroying the sink.
    void SetProfile(DrawProfile* profile);
    DrawProfile* Profile() const;
    void Clear(const std::array<float,4>& color);
    void Submit(std::span<const uint8_t> packet, const VertexLayout& layout);
    std::shared_ptr<GpuTexture> Upload(uint32_t width, uint32_t height, std::span<const uint8_t> rgba);
    void DrawTriangles(std::span<const ScreenVertex> vertices, const GxDrawState& state,
                       TriangleTopology topology = TriangleTopology::List, std::span<const MotionVertex> motion = {});
    // Publish the completed XFB's matches before Present. Debug readback is
    // native-sized, independent of the window, and never feeds GX copies.
    void SetMotionGroups(const MotionGroups& valid);
    std::vector<uint8_t> ReadMotionDebug();
    void AttachWindow(void* hwnd, bool vsync = true, DlssMode mode = DlssMode::Off);
    // Change between frames. Returns whether the next GX draws need motion data.
    bool SetDlss(DlssMode mode, bool geometry);
    PresentationInfo Presentation() const;
    // Window output only. Can be changed between frames without rebuilding the EFB.
    void SetFsr1(bool enabled);
    // Draw over the finished image in the client-sized back buffer. The callback
    // must restore pipeline state and must not retain back-buffer references.
    using Overlay = std::function<void(ID3D11DeviceContext*, unsigned, unsigned)>;
    void SetOverlay(Overlay overlay);
    // Center the next frame at the given aspect over a repeating square tile.
    // Presentation only. The EFB and overlay keep their original dimensions.
    void SetFrameBorder(float aspect, std::shared_ptr<GpuTexture> tile);
    void Present();
    std::vector<uint8_t> ReadRgba8();
    // Immutable full-target copy, independent of subsequent clears and draws.
    std::shared_ptr<GpuTexture> Snapshot(bool halfScale, bool opaque);
    static std::vector<uint8_t> ReadSnapshot(const GpuTexture& snapshot);
private:
    friend class Display;
    static std::shared_ptr<GpuTexture> NativeView(const std::shared_ptr<GpuTexture>& image);
    std::shared_ptr<GpuTexture> ComposePrefix(const GpuTexture& half, const GpuTexture& previous);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
