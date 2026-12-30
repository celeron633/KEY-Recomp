// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "gx/d3d11_renderer.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <unordered_map>

namespace key::gx {
using Microsoft::WRL::ComPtr;

namespace dx11 {
void Check(HRESULT hr, const char* operation);

struct Surface {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11UnorderedAccessView> output;
    uint32_t width{}, height{};
};
}

struct GpuTexture {
    ComPtr<ID3D11ShaderResourceView> view;
    dx11::Surface snapshot, scaled;
    std::shared_ptr<GpuTexture> nativeView;
};

struct D3D11Renderer::Impl {
    static constexpr UINT TextureSlots = MaxTevStages + MaxIndirectStages;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    RenderQuality quality;
    uint32_t width, height;
    RendererStats stats;
    DrawProfile* profile = nullptr;

    Impl(uint32_t w, uint32_t h, Adapter adapter, RenderQuality q, MotionMode mode);
    void ComputeShader(const char* entry, ComPtr<ID3D11ComputeShader>& shader, const char* hlsl = nullptr);

    // Pipeline state and the pending triangle batch.
    struct StreamBuffer {
        ComPtr<ID3D11Buffer> buffer;
        UINT capacity = 0, cursor = 0;
    } vertexStream, indexStream, motionStream;
    MotionMode motionMode;
    std::vector<MotionVertex> motionBatch;
    ComPtr<ID3D11RenderTargetView> motionTarget;
    ComPtr<ID3D11ShaderResourceView> motionSource, groupView;
    ComPtr<ID3D11Texture2D> groupFlags;
    ComPtr<ID3D11ComputeShader> visualize;
    dx11::Surface debugImage;
    void BindTargets();
    void InitMotion();
    void SwitchMotion(bool enabled);
    void BindMotionInputs();
    void ResetMotion();
    ID3D11Texture2D* Visualize(UINT w, UINT h);
    struct DrawShaders {
        ComPtr<ID3D11VertexShader> vertex;
        ComPtr<ID3D11InputLayout> layout;
        ComPtr<ID3D11PixelShader> pixel, indirect;
        std::array<ComPtr<ID3D11PixelShader>,3> modulate;
    } shaders[2];
    DrawShaders* current{};
    void SelectShaders(bool motion);
    ComPtr<ID3D11Buffer> indirectUniforms;
    ComPtr<ID3D11Buffer> uniforms;
    std::array<ComPtr<ID3D11RasterizerState>,3> rasterizers, clippedRasterizers;
    std::unordered_map<unsigned,ComPtr<ID3D11BlendState>> blends;
    std::unordered_map<unsigned,ComPtr<ID3D11DepthStencilState>> depths;
    std::unordered_map<unsigned,ComPtr<ID3D11SamplerState>> samplers;
    std::vector<ScreenVertex> batch;
    std::vector<uint16_t> indices;
    GxDrawState batchState;

    ID3D11SamplerState* Sampler(unsigned mode);
    void Bind(const GxDrawState& state);
    template<class T> UINT Stream(StreamBuffer& stream, std::span<const T> data, D3D11_BIND_FLAG bind);
    void Draw(std::span<const ScreenVertex> vertices, std::span<const uint16_t> elements = {});
    bool Matches(const GxDrawState& state) const;
    void Append(std::span<const ScreenVertex> vertices, const GxDrawState& state, TriangleTopology topology,
                std::span<const MotionVertex> motion);
    void Flush();

    // Native readback and presentation share the resolved EFB.
    ComPtr<ID3D11Texture2D> target, resolved, staging;
    ComPtr<ID3D11RenderTargetView> view;
    ComPtr<ID3D11DepthStencilView> depthView;
    ComPtr<ID3D11ShaderResourceView> source;
    ComPtr<ID3D11ComputeShader> copyOpaque, downsample, composePrefix;
    dx11::Surface native;
    bool resolveDirty = true, nativeDirty = true;
    std::vector<std::shared_ptr<GpuTexture>> snapshots;

    void InitEfb();
    dx11::Surface CreateSurface(UINT w, UINT h, DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM);
    std::shared_ptr<GpuTexture> AcquireSnapshot(UINT w, UINT h, bool scaled);
    void Resolve();
    void Dispatch(ID3D11ComputeShader* shader, ID3D11ShaderResourceView* input, const dx11::Surface& dest,
                  ID3D11ShaderResourceView* previous = nullptr);
    ID3D11Texture2D* NativePixels();

    // Client-sized surfaces never feed GX copies.
    bool fsr1 = false;
    ComPtr<ID3D11ComputeShader> resample, fxaa, easu, rcas;
    dx11::Surface resized, filtered, upscaled, sharpened;
    struct Dlss;
    std::shared_ptr<Dlss> dlss;
    DlssMode requested = DlssMode::Off;
    bool attempted{}, requestedGeometry{};
    PresentationInfo presentation;
    void CreateSwap(DlssMode mode);
    void ChangeDlss(DlssMode mode, bool geometry);
    void InitDlss(IDXGIAdapter* adapter, ComPtr<IDXGIFactory>& factory, DlssMode mode);
    ID3D11Texture2D* EvaluateDlss(UINT w, UINT h);
    ComPtr<IDXGISwapChain> swap;
    HWND window{};
    Overlay overlay;
    UINT backWidth{}, backHeight{};
    float frameAspect{};
    std::shared_ptr<GpuTexture> borderTile;
    ComPtr<ID3D11ComputeShader> tileShader;
    dx11::Surface border;
    UINT syncInterval = 1;
};
}
