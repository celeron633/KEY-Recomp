// SPDX-License-Identifier: GPL-3.0-only
#include "renderer_impl.h"
#include "compute_shader.h"
#include "draw_shader.h"
#include "fsr1_shader.h"
#include <d3dcompiler.h>
#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace key::gx {
using dx11::Check;

void dx11::Check(HRESULT hr, const char* operation) {
    if (SUCCEEDED(hr)) return;
    std::ostringstream message;
    message << operation << " failed (HRESULT 0x" << std::hex << uint32_t(hr) << ")";
    throw std::runtime_error(message.str());
}

namespace {
ComPtr<ID3DBlob> Compile(std::string_view source, const char* entry, const char* profile,
                         const char* stages = "8", bool indirect=false, bool motion=false) {
    ComPtr<ID3DBlob> code, errors;
    const D3D_SHADER_MACRO defines[]{{"TEV_LIMIT",stages}, {"INDIRECT",indirect ? "1" : "0"},
                                     {"MOTION",motion ? "1" : "0"}, {nullptr,nullptr}};
    HRESULT hr = D3DCompile(source.data(), source.size(), "gx", defines, nullptr, entry,
                           profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (FAILED(hr) && errors) throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
    Check(hr, "D3DCompile");
    return code;
}

static_assert(MaxTevStages+MaxIndirectStages==12 && sizeof(IndirectParameters)==320);
static_assert(MaxTevStages == 8 && sizeof(ScreenVertex) == 116);
static_assert(offsetof(TevParameters, alphaTest) == 320 && offsetof(TevParameters, swapTables) == 324 &&
              sizeof(TevParameters) == 336);
}

void D3D11Renderer::Impl::ComputeShader(const char* entry, ComPtr<ID3D11ComputeShader>& shader, const char* hlsl) {
    const auto code = Compile(hlsl ? hlsl : dx11::computeShader, entry, "cs_5_0");
    Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), entry);
}

void D3D11Renderer::SetFsr1(bool enabled) {
    auto& gpu = *impl_;
    if (enabled == gpu.fsr1) return;
    if (enabled && !gpu.rcas) {
        gpu.ComputeShader("Easu", gpu.easu, dx11::fsr1Shader);
        gpu.ComputeShader("Rcas", gpu.rcas, dx11::fsr1Shader);
    }
    if (!enabled) {
        gpu.upscaled = {};
        gpu.sharpened = {};
    }
    gpu.fsr1 = enabled;
}

D3D11Renderer::Impl::Impl(uint32_t w, uint32_t h, Adapter adapter, RenderQuality q, MotionMode mode)
    : quality(q), width(w), height(h), motionMode(mode) {
    if (!q.Valid() || !w || !h || std::max(w, h) > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION / q.scale)
        throw std::invalid_argument("Invalid EFB size, resolution scale or MSAA sample count");
    constexpr D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    const auto driver = adapter == Adapter::Warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE;
    Check(D3D11CreateDevice(nullptr, driver, nullptr, 0, &level, 1, D3D11_SDK_VERSION,
                           &device, nullptr, &context), "D3D11CreateDevice");
    InitEfb();
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.DepthClipEnable = TRUE;
    raster.MultisampleEnable = q.samples > 1;
    constexpr D3D11_CULL_MODE modes[]{D3D11_CULL_NONE, D3D11_CULL_BACK, D3D11_CULL_FRONT};
    for (size_t i = 0; i < rasterizers.size(); ++i) {
        raster.CullMode = modes[i];
        raster.ScissorEnable = FALSE;
        Check(device->CreateRasterizerState(&raster, &rasterizers[i]), "Create rasterizer");
        raster.ScissorEnable = TRUE;
        Check(device->CreateRasterizerState(&raster, &clippedRasterizers[i]), "Create clipped rasterizer");
    }

    D3D11_BUFFER_DESC params{};
    params.ByteWidth = sizeof(TevParameters);
    params.Usage = D3D11_USAGE_DEFAULT;
    params.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    Check(device->CreateBuffer(&params, nullptr, &uniforms), "Create TEV constants");
    context->PSSetConstantBuffers(0, 1, uniforms.GetAddressOf());
    params.ByteWidth=sizeof(IndirectParameters);
    Check(device->CreateBuffer(&params, nullptr, &indirectUniforms), "Create indirect constants");
    context->PSSetConstantBuffers(1, 1, indirectUniforms.GetAddressOf());
    SelectShaders(mode != MotionMode::Off);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

void D3D11Renderer::Impl::SelectShaders(bool motion) {
    auto& cached = shaders[motion];
    if (!cached.vertex) {
        const auto vs = Compile(dx11::drawShader, "VS","vs_5_0","8",false,motion);
        const auto ps = Compile(dx11::drawShader, "PS","ps_5_0","8",false,motion);
        DrawShaders next;
        Check(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &next.vertex), "Create VS");
        Check(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &next.pixel), "Create PS");
        // Keep the direct variants small and avoid compiling on the first
        // in-game draw that uses indirect texture coordinates.
        constexpr const char* limits[]{"1","2","8"};
        for (size_t i = 0; i < next.modulate.size(); ++i) {
            const auto tex = Compile(dx11::drawShader, "Modulate", "ps_5_0", limits[i],false,motion);
            Check(device->CreatePixelShader(tex->GetBufferPointer(), tex->GetBufferSize(), nullptr, &next.modulate[i]),
                  "Create textured PS");
        }
        const auto ind=Compile(dx11::drawShader, "Modulate","ps_5_0","8",true,motion);
        Check(device->CreatePixelShader(ind->GetBufferPointer(),ind->GetBufferSize(),nullptr,&next.indirect),
              "Create indirect PS");
        D3D11_INPUT_ELEMENT_DESC fields[5 + MaxTevStages]{
            {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,8,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",1,DXGI_FORMAT_R8G8B8A8_UNORM,0,offsetof(ScreenVertex,rgba1),D3D11_INPUT_PER_VERTEX_DATA,0},
            {"DEPTH",0,DXGI_FORMAT_R32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        for (unsigned i=0; i<MaxTevStages; ++i)
            fields[i+4] = {"TEXCOORD",i,DXGI_FORMAT_R32G32B32_FLOAT,0,16+i*12,D3D11_INPUT_PER_VERTEX_DATA,0};
        fields[4+MaxTevStages] = {"MOTION",0,DXGI_FORMAT_R32G32B32_FLOAT,1,0,D3D11_INPUT_PER_VERTEX_DATA,0};
        Check(device->CreateInputLayout(fields, 4+MaxTevStages+motion, vs->GetBufferPointer(), vs->GetBufferSize(), &next.layout), "Create input layout");
        cached = std::move(next);
    }
    current = &cached;
    context->VSSetShader(current->vertex.Get(),nullptr,0);
    context->IASetInputLayout(current->layout.Get());
}

D3D11Renderer::D3D11Renderer(uint32_t width, uint32_t height, Adapter adapter, RenderQuality quality, MotionMode motion)
    : impl_(std::make_unique<Impl>(width, height, adapter, quality, motion)) {}
D3D11Renderer::~D3D11Renderer() = default;
uint32_t D3D11Renderer::Width() const { return impl_->width; }
uint32_t D3D11Renderer::Height() const { return impl_->height; }
RendererStats D3D11Renderer::Stats() const { return impl_->stats; }
void D3D11Renderer::SetProfile(DrawProfile* profile) { impl_->profile = profile; }
DrawProfile* D3D11Renderer::Profile() const { return impl_->profile; }
}
