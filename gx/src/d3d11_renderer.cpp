// SPDX-License-Identifier: GPL-3.0-only
#include "gx/d3d11_renderer.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <bit>
#include <unordered_map>
#include <cstring>
#include <stdexcept>
#include <sstream>

namespace key::gx {
namespace {
using Microsoft::WRL::ComPtr;
void Check(HRESULT hr, const char* operation) {
    if (SUCCEEDED(hr)) return;
    std::ostringstream message;
    message << operation << " failed (HRESULT 0x" << std::hex << uint32_t(hr) << ")";
    throw std::runtime_error(message.str());
}

constexpr char shader[] = R"(
struct Vertex { float4 pos : SV_POSITION; float4 color : COLOR0; float3 stq[8] : TEXCOORD0; };
Vertex VS(float2 pos : POSITION, float4 color : COLOR0, float3 stq[8] : TEXCOORD0, float z : DEPTH) {
    Vertex v;
    v.pos = float4(pos, z, 1);
    v.color = color;
    v.stq = stq;
    return v;
}
float4 PS(Vertex v) : SV_TARGET { return v.color; }
Texture2D images[8] : register(t0);
RWTexture2D<unorm float4> outputImage : register(u0);
[numthreads(8,8,1)]
void CopyOpaque(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    uint2 p = id.xy;
    uint sw, sh;
    images[0].GetDimensions(sw, sh);
    float3 rgb;
    if (sw == w) {
        rgb = images[0][p].rgb;
    } else {
        // Match TextureCopy::WriteColor's integer 2x2 box and tie rounding.
        uint3 sum = 2;
        [unroll] for (uint i=0; i<4; ++i)
            sum += uint3(round(images[0][2*p+uint2(i&1,i>>1)].rgb * 255));
        rgb = float3(sum >> 2) / 255;
    }
    outputImage[p] = float4(rgb, 1);
}
SamplerState filters[8] : register(s0);
cbuffer Tev : register(b0) {
    float4 regs[4];
    float4 konst[8];
    uint4 stages[8];
    uint alphaTest;
};
bool CompareAlpha(uint a, uint refValue, uint func) {
    switch (func) {
    case 0: return false;
    case 1: return a < refValue;
    case 2: return a == refValue;
    case 3: return a <= refValue;
    case 4: return a > refValue;
    case 5: return a != refValue;
    case 6: return a >= refValue;
    default: return true;
    }
}
bool PassesAlphaTest(float alpha) {
    uint a = (uint)round(saturate(alpha) * 255.0);
    bool first = CompareAlpha(a, alphaTest & 255, (alphaTest >> 16) & 7);
    bool second = CompareAlpha(a, (alphaTest >> 8) & 255, (alphaTest >> 19) & 7);
    switch (alphaTest >> 22) {
    case 0: return first && second;
    case 1: return first || second;
    case 2: return first != second;
    default: return first == second;
    }
}
float3 Color(uint sel, float4 r[4], float4 tex, float4 ras, float4 k) {
    if (sel < 8) {
        float4 val = r[sel>>1];
        return (sel & 1) ? val.aaa : val.rgb;
    }
    if (sel == 8) return tex.rgb;
    if (sel == 9) return tex.aaa;
    if (sel == 10) return ras.rgb;
    if (sel == 11) return ras.aaa;
    if (sel == 12) return 1;
    if (sel == 13) return 0.5;
    if (sel == 14) return k.rgb;
    return 0;
}
float Alpha(uint sel, float4 r[4], float4 tex, float4 ras, float4 k) {
    if (sel < 4) return r[sel].a;
    if (sel == 4) return tex.a;
    if (sel == 5) return ras.a;
    if (sel == 6) return k.a;
    return 0;
}
float4 Input(uint rgb, uint a, float4 r[4], float4 tex, float4 ras, float4 k) {
    return float4(Color(rgb & 15, r, tex, ras, k), Alpha(a & 7, r, tex, ras, k));
}
float TevScale(uint op) {
    uint scale = (op >> 20) & 3;
    return scale == 3 ? 0.5 : float(1u << scale);
}
float4 Combine(uint4 op, float4 k, float4 r[4], float4 tex, float4 ras) {
    uint c = op.x, a = op.y;
    float4 src = Input(c>>12, a>>13, r, tex, ras, k);
    float4 dst = Input(c>>8, a>>10, r, tex, ras, k);
    float4 weight = Input(c>>4, a>>7, r, tex, ras, k);
    float4 add = Input(c, a>>4, r, tex, ras, k);
    float4 result = add + lerp(src, dst, weight);
    result.rgb *= TevScale(c);
    result.a *= TevScale(a);
    if (c & 0x80000) result.rgb = saturate(result.rgb);
    if (a & 0x80000) result.a = saturate(result.a);
    return result;
}
float4 Modulate(Vertex v) : SV_TARGET {
    float4 r[4] = {regs[0], regs[1], regs[2], regs[3]};
    [unroll] for (uint i = 0; i < TEV_LIMIT; ++i) {
        uint4 op = stages[i];
        [branch] if (!op.w) break;
        float3 coord = v.stq[i];
        float2 uv = coord.z == 0 ? coord.xy : coord.xy / coord.z;
        float4 tex = images[i].SampleLevel(filters[i], uv, 0);
        float4 value = Combine(op, konst[i], r, tex, v.color);
        r[op.x>>22].rgb = value.rgb;
        r[op.y>>22].a = value.a;
    }
    if (!PassesAlphaTest(r[0].a)) discard;
    return r[0];
}
)";

ComPtr<ID3DBlob> Compile(const char* entry, const char* profile, const char* stages = "8") {
    ComPtr<ID3DBlob> code, errors;
    const D3D_SHADER_MACRO defines[]{{"TEV_LIMIT",stages}, {nullptr,nullptr}};
    HRESULT hr = D3DCompile(shader, sizeof(shader)-1, "gx", defines, nullptr, entry,
                           profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (FAILED(hr) && errors) throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
    Check(hr, "D3DCompile");
    return code;
}

constexpr UINT DirectStride = 12;
static_assert(MaxTevStages == 8 && sizeof(ScreenVertex) == 112);
static_assert(offsetof(TevParameters, alphaTest) == 320 && sizeof(TevParameters) == 336);
}

struct GpuTexture {
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11Texture2D> snapshot;
    ComPtr<ID3D11UnorderedAccessView> output;
    uint32_t width{}, height{};
};

struct D3D11Renderer::Impl {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> target, staging;
    ComPtr<ID3D11ShaderResourceView> source;
    ComPtr<ID3D11ComputeShader> copyOpaque;
    std::vector<std::shared_ptr<GpuTexture>> snapshots;
    ComPtr<ID3D11RenderTargetView> view;
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11PixelShader> pixel;
    std::array<ComPtr<ID3D11PixelShader>,3> modulate;
    ComPtr<ID3D11Buffer> uniforms;
    ComPtr<ID3D11DepthStencilView> depthView;
    std::array<ComPtr<ID3D11RasterizerState>,3> rasterizers;
    std::unordered_map<unsigned,ComPtr<ID3D11BlendState>> blends;
    std::unordered_map<unsigned,ComPtr<ID3D11DepthStencilState>> depths;
    std::unordered_map<unsigned,ComPtr<ID3D11SamplerState>> samplers;
    ComPtr<IDXGISwapChain> swap;
    UINT syncInterval = 1;
    uint32_t width, height;
    UINT capacity = 0, cursor = 0;
    std::vector<ScreenVertex> batch;
    GxDrawState batchState;
    RendererStats stats;

    Impl(uint32_t w, uint32_t h, Adapter adapter) : width(w), height(h) {
        constexpr D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        const auto driver = adapter == Adapter::Warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE;
        Check(D3D11CreateDevice(nullptr, driver, nullptr, 0, &level, 1, D3D11_SDK_VERSION,
                               &device, nullptr, &context), "D3D11CreateDevice");
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        Check(device->CreateTexture2D(&desc, nullptr, &target), "Create render target");
        Check(device->CreateRenderTargetView(target.Get(), nullptr, &view), "Create RTV");
        Check(device->CreateShaderResourceView(target.Get(), nullptr, &source), "Create EFB source");
        const auto cs = Compile("CopyOpaque", "cs_5_0");
        Check(device->CreateComputeShader(cs->GetBufferPointer(), cs->GetBufferSize(), nullptr, &copyOpaque),
              "Create EFB copy shader");
        auto z = desc;
        z.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        z.Format = DXGI_FORMAT_D32_FLOAT;
        ComPtr<ID3D11Texture2D> depth;
        Check(device->CreateTexture2D(&z, nullptr, &depth), "Create depth buffer");
        Check(device->CreateDepthStencilView(depth.Get(), nullptr, &depthView), "Create depth view");
        context->OMSetRenderTargets(1, view.GetAddressOf(), depthView.Get());
        D3D11_VIEWPORT viewport{0,0,float(w),float(h),0,1};
        context->RSSetViewports(1, &viewport);
        D3D11_RASTERIZER_DESC raster{};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.DepthClipEnable = TRUE;
        constexpr D3D11_CULL_MODE modes[]{D3D11_CULL_NONE, D3D11_CULL_BACK, D3D11_CULL_FRONT};
        for (size_t i = 0; i < rasterizers.size(); ++i) {
            raster.CullMode = modes[i];
            Check(device->CreateRasterizerState(&raster, &rasterizers[i]), "Create rasterizer");
        }

        const auto vs = Compile("VS","vs_5_0"), ps = Compile("PS","ps_5_0");
        ComPtr<ID3D11VertexShader> vertex;
        Check(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertex), "Create VS");
        Check(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &pixel), "Create PS");
        context->VSSetShader(vertex.Get(), nullptr, 0);
        // Compile the common short pipelines up front. Identical TEV math,
        // but the driver can discard unused texture samples and registers.
        constexpr const char* limits[]{"1","2","8"};
        for (size_t i = 0; i < modulate.size(); ++i) {
            const auto tex = Compile("Modulate", "ps_5_0", limits[i]);
            Check(device->CreatePixelShader(tex->GetBufferPointer(), tex->GetBufferSize(), nullptr, &modulate[i]),
                  "Create textured PS");
        }
        D3D11_BUFFER_DESC params{};
        params.ByteWidth = sizeof(TevParameters);
        params.Usage = D3D11_USAGE_DEFAULT;
        params.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        Check(device->CreateBuffer(&params, nullptr, &uniforms), "Create TEV constants");
        context->PSSetConstantBuffers(0, 1, uniforms.GetAddressOf());
        D3D11_INPUT_ELEMENT_DESC fields[3 + MaxTevStages]{
            {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,8,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"DEPTH",0,DXGI_FORMAT_R32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        for (unsigned i=0; i<MaxTevStages; ++i)
            fields[i+3] = {"TEXCOORD",i,DXGI_FORMAT_R32G32B32_FLOAT,0,16+i*12,D3D11_INPUT_PER_VERTEX_DATA,0};
        ComPtr<ID3D11InputLayout> input;
        Check(device->CreateInputLayout(fields, std::size(fields), vs->GetBufferPointer(), vs->GetBufferSize(), &input), "Create input layout");
        context->IASetInputLayout(input.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    ID3D11SamplerState* Sampler(unsigned mode) {
        auto& sampler = samplers[mode & 31];
        if (!sampler) {
            const D3D11_TEXTURE_ADDRESS_MODE wrap[]{D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_WRAP,
                D3D11_TEXTURE_ADDRESS_MIRROR};
            if ((mode & 3) == 3 || ((mode >> 2) & 3) == 3) throw std::runtime_error("Invalid GX wrap mode");
            D3D11_SAMPLER_DESC s{};
            s.AddressU = wrap[mode & 3];
            s.AddressV = wrap[(mode >> 2) & 3];
            s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            s.Filter = mode & 16 ? D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_POINT;
            Check(device->CreateSamplerState(&s, &sampler), "Create sampler");
        }
        return sampler.Get();
    }

    void Bind(const GxDrawState& state) {
        const auto b = state.blend;
        auto& blend = blends[b & 0xFFF];
        if (!blend) {
            const D3D11_BLEND factors[]{D3D11_BLEND_ZERO,D3D11_BLEND_ONE,D3D11_BLEND_SRC_COLOR,
                D3D11_BLEND_INV_SRC_COLOR,D3D11_BLEND_SRC_ALPHA,D3D11_BLEND_INV_SRC_ALPHA,
                D3D11_BLEND_DEST_ALPHA,D3D11_BLEND_INV_DEST_ALPHA};
            const unsigned src = b>>8 & 7, dst = b>>5 & 7;
            D3D11_BLEND_DESC desc{};
            auto& rt = desc.RenderTarget[0];
            rt.BlendEnable = b & 1;
            rt.SrcBlend = src == 2 ? D3D11_BLEND_DEST_COLOR : src == 3 ? D3D11_BLEND_INV_DEST_COLOR : factors[src];
            rt.DestBlend = factors[dst];
            rt.BlendOp = D3D11_BLEND_OP_ADD;
            rt.SrcBlendAlpha = D3D11_BLEND_ONE;
            rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
            rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
            rt.RenderTargetWriteMask = ((b & 8) ? 7 : 0) | ((b & 16) ? 8 : 0);
            Check(device->CreateBlendState(&desc, &blend), "Create blend state");
        }
        auto& depth = depths[state.depth & 31];
        if (!depth) {
            D3D11_DEPTH_STENCIL_DESC desc{};
            desc.DepthEnable = state.depth & 1;
            desc.DepthWriteMask = (state.depth & 16) ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
            desc.DepthFunc = D3D11_COMPARISON_FUNC(1 + ((state.depth >> 1) & 7));
            Check(device->CreateDepthStencilState(&desc, &depth), "Create depth state");
        }
        context->OMSetDepthStencilState(depth.Get(), 0);
        context->OMSetBlendState(blend.Get(), nullptr, 0xFFFFFFFF);
        context->UpdateSubresource(uniforms.Get(), 0, nullptr, &state.tev, 0, 0);
        ID3D11ShaderResourceView* srvs[MaxTevStages]{};
        ID3D11SamplerState* filters[MaxTevStages]{};
        for (unsigned i=0; i<MaxTevStages; ++i) {
            if (!state.tev.stages[i][3]) break;
            if (state.images[i]) srvs[i] = state.images[i]->view.Get();
            filters[i] = Sampler(state.modes[i]);
        }
        context->PSSetShaderResources(0, MaxTevStages, srvs);
        context->PSSetSamplers(0, MaxTevStages, filters);
    }

    void Draw(std::span<const ScreenVertex> vertices) {
        const UINT count = vertices.size();
        if (!count) return;
        if (count > capacity) {
            D3D11_BUFFER_DESC desc{};
            // Reserve room for many small GX packets. Do not rename a large
            // dynamic resource for every subsequent three-vertex draw.
            desc.ByteWidth = UINT(sizeof(ScreenVertex)) * std::bit_ceil(std::max(count, 32768u));
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            ComPtr<ID3D11Buffer> next;
            Check(device->CreateBuffer(&desc, nullptr, &next), "Create vertex buffer");
            buffer = std::move(next);
            capacity = desc.ByteWidth / sizeof(ScreenVertex);
            cursor = 0;
            const UINT stride = sizeof(ScreenVertex), offset = 0;
            context->IASetVertexBuffers(0, 1, buffer.GetAddressOf(), &stride, &offset);
        }
        // Only append to unused storage. At wrap, DISCARD allows the driver
        // to keep the old contents alive for draws still in flight.
        if (count > capacity - cursor) cursor = 0;
        const auto mode = cursor ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD;
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Check(context->Map(buffer.Get(), 0, mode, 0, &mapped), "Map vertices");
        std::memcpy(static_cast<ScreenVertex*>(mapped.pData) + cursor, vertices.data(), vertices.size_bytes());
        context->Unmap(buffer.Get(), 0);
        context->Draw(count, cursor);
        ++stats.draws;
        cursor += count;
    }

    bool Matches(const GxDrawState& state) const {
        // Compare float bit patterns and exclude the constant buffer's tail padding.
        constexpr auto bytes = offsetof(TevParameters, alphaTest) + sizeof(uint32_t);
        return state.cull == batchState.cull && state.blend == batchState.blend &&
               state.depth == batchState.depth && state.images == batchState.images &&
               state.modes == batchState.modes && !std::memcmp(&state.tev, &batchState.tev, bytes);
    }

    void Flush() {
        if (batch.empty()) return;
        Draw(batch);
        batch.clear();
        batchState.images = {};
    }

    void Append(std::span<const ScreenVertex> vertices, const GxDrawState& state) {
        if (vertices.empty() || state.cull == CullMode::All) return;
        if (vertices.size() % 3) throw std::invalid_argument("Incomplete GX triangle");
        constexpr size_t limit = 8192;
        if (!batch.empty() && (batch.size() + vertices.size() > limit || !Matches(state))) Flush();
        if (batch.empty()) {
            // Bind while the originating FIFO command still owns diagnostics.
            context->RSSetState(rasterizers.at(static_cast<size_t>(state.cull)).Get());
            const auto& stages = state.tev.stages;
            const auto variant = !stages[1][3] ? 0 : !stages[2][3] ? 1 : 2;
            context->PSSetShader(modulate[variant].Get(), nullptr, 0);
            Bind(state);
            if (vertices.size() >= limit) return Draw(vertices);
            batchState = state;
        }
        batch.insert(batch.end(), vertices.begin(), vertices.end());
    }
};

D3D11Renderer::D3D11Renderer(uint32_t width, uint32_t height, Adapter adapter)
    : impl_(std::make_unique<Impl>(width, height, adapter)) {}
D3D11Renderer::~D3D11Renderer() = default;
uint32_t D3D11Renderer::Width() const { return impl_->width; }
uint32_t D3D11Renderer::Height() const { return impl_->height; }
RendererStats D3D11Renderer::Stats() const { return impl_->stats; }

void D3D11Renderer::Clear(const std::array<float,4>& color) {
    impl_->Flush();
    impl_->context->ClearDepthStencilView(impl_->depthView.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    impl_->context->ClearRenderTargetView(impl_->view.Get(), color.data());
}

void D3D11Renderer::Submit(std::span<const uint8_t> packet, const VertexLayout& layout) {
    if (packet.empty()) throw std::invalid_argument("Empty GX packet");
    const uint8_t op = packet[0];
    if ((op == 0 || op == 0x48) && packet.size() == 1) return;
    if (op == 8 && packet.size() == 6) {
        const auto reg = packet[1];
        if (reg == 0x50 || reg == 0x60 || (reg >= 0x70 && reg <= 0x97 && (reg & 15) < 8)) return;
    }
    if ((op & 0xF8) != 0x90 || packet.size() < 3) {
        std::ostringstream message;
        // Version 1 FIFO captures compare this diagnostic verbatim.
        message << "Unsupported KEYGX DX11 packet 0x" << std::hex << unsigned(op);
        throw std::runtime_error(message.str());
    }
    // VCD direct POS + CLR0, VAT XY/F32 + RGBA/RGBA8.
    if (layout.low != 0x2200 || layout.high || (layout.a & 0x1E00F) != 0x16008)
        throw std::runtime_error("DX11 requires direct XY/F32 and RGBA8");
    const UINT count = (UINT(packet[1]) << 8) | packet[2];
    if (count % 3 || packet.size() != 3 + count * DirectStride)
        throw std::runtime_error("Invalid triangle list");
    std::vector<ScreenVertex> vertices(count);
    for (UINT i = 0; i < count; ++i) {
        const auto* p = packet.data() + 3 + i * DirectStride;
        vertices[i].x = std::bit_cast<float>(GxBig32(p));
        vertices[i].y = std::bit_cast<float>(GxBig32(p + 4));
        std::memcpy(vertices[i].rgba.data(), p + 8, 4);
    }
    impl_->Flush();
    impl_->context->RSSetState(impl_->rasterizers[0].Get());
    impl_->context->PSSetShader(impl_->pixel.Get(), nullptr, 0);
    impl_->context->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    impl_->context->OMSetDepthStencilState(nullptr, 0);
    impl_->Draw(vertices);
}

std::shared_ptr<GpuTexture> D3D11Renderer::Upload(uint32_t w, uint32_t h, std::span<const uint8_t> rgba) {
    if (!w || !h || w > 1024 || h > 1024 || rgba.size() != w * h * 4)
        throw std::runtime_error("Invalid GX quad texture extent");
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const D3D11_SUBRESOURCE_DATA data{rgba.data(), w * 4, 0};
    ComPtr<ID3D11Texture2D> image;
    auto texture = std::make_shared<GpuTexture>();
    Check(impl_->device->CreateTexture2D(&desc, &data, &image), "Upload GX texture");
    Check(impl_->device->CreateShaderResourceView(image.Get(), nullptr, &texture->view), "Bind GX texture");
    ++impl_->stats.uploads;
    impl_->stats.uploadBytes += rgba.size();
    return texture;
}

void D3D11Renderer::DrawTriangles(std::span<const ScreenVertex> vertices, const GxDrawState& state) {
    impl_->Append(vertices, state);
}

void D3D11Renderer::AttachWindow(void* hwnd, bool vsync) {
    ComPtr<IDXGIDevice> device;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory> factory;
    Check(impl_->device.As(&device), "Query DXGI device");
    Check(device->GetAdapter(&adapter), "Query DXGI adapter");
    Check(adapter->GetParent(IID_PPV_ARGS(&factory)), "Query DXGI factory");
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferDesc.Width = impl_->width;
    desc.BufferDesc.Height = impl_->height;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.OutputWindow = static_cast<HWND>(hwnd);
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    Check(factory->CreateSwapChain(impl_->device.Get(), &desc, &impl_->swap), "Create swap chain");
    Check(factory->MakeWindowAssociation(desc.OutputWindow, DXGI_MWA_NO_ALT_ENTER), "Set window options");
    impl_->syncInterval = vsync ? 1 : 0;
}

void D3D11Renderer::Present() {
    impl_->Flush();
    if (!impl_->swap) {
        // Headless playback has no DXGI Present to submit the command
        // buffer. Submit once per XFB before the next vertex map stalls.
        impl_->context->Flush();
        return;
    }
    ComPtr<ID3D11Texture2D> back;
    Check(impl_->swap->GetBuffer(0, IID_PPV_ARGS(&back)), "Acquire back buffer");
    impl_->context->CopyResource(back.Get(), impl_->target.Get());
    Check(impl_->swap->Present(impl_->syncInterval, 0), "Present GX display copy");
}

std::shared_ptr<GpuTexture> D3D11Renderer::Snapshot(bool halfScale, bool opaque) {
    auto& gpu = *impl_;
    gpu.Flush();
    if (halfScale && (!opaque || (gpu.width | gpu.height) & 1))
        throw std::invalid_argument("Unsupported half-scale snapshot");
    const auto w = gpu.width >> halfScale, h = gpu.height >> halfScale;
    std::shared_ptr<GpuTexture> image;
    for (const auto& slot : gpu.snapshots) {
        if (slot.use_count() == 1 && slot->width == w && slot->height == h) {
            image = slot;
            break;
        }
    }
    if (!image) {
        image = std::make_shared<GpuTexture>();
        image->width = w;
        image->height = h;
        D3D11_TEXTURE2D_DESC desc{};
        gpu.target->GetDesc(&desc);
        desc.Width = w;
        desc.Height = h;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        Check(gpu.device->CreateTexture2D(&desc, nullptr, &image->snapshot), "Create EFB snapshot");
        Check(gpu.device->CreateShaderResourceView(image->snapshot.Get(), nullptr, &image->view), "Bind snapshot");
        Check(gpu.device->CreateUnorderedAccessView(image->snapshot.Get(), nullptr, &image->output), "Bind copy output");
        if (gpu.snapshots.size() < 12) gpu.snapshots.push_back(image);
    }
    auto* ctx = gpu.context.Get();
    if (!opaque) {
        ctx->CopyResource(image->snapshot.Get(), gpu.target.Get());
    } else {
        // The pooled destination may still be bound by a previous draw.
        ID3D11ShaderResourceView* empty[MaxTevStages]{};
        ID3D11UnorderedAccessView* none = nullptr;
        ctx->PSSetShaderResources(0, MaxTevStages, empty);
        ctx->OMSetRenderTargets(0, nullptr, nullptr);
        ctx->CSSetShader(gpu.copyOpaque.Get(), nullptr, 0);
        ctx->CSSetShaderResources(0, 1, gpu.source.GetAddressOf());
        ctx->CSSetUnorderedAccessViews(0, 1, image->output.GetAddressOf(), nullptr);
        ctx->Dispatch((w+7)/8, (h+7)/8, 1);
        ctx->CSSetShaderResources(0, 1, empty);
        ctx->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
        ctx->OMSetRenderTargets(1, gpu.view.GetAddressOf(), gpu.depthView.Get());
    }
    return image;
}

static std::vector<uint8_t> ReadPixels(ID3D11Texture2D* target, ComPtr<ID3D11Texture2D>& staging) {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    target->GetDevice(&device);
    device->GetImmediateContext(&context);
    D3D11_TEXTURE2D_DESC desc{};
    target->GetDesc(&desc);
    if (!staging) {
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Check(device->CreateTexture2D(&desc, nullptr, &staging), "Create readback");
    }
    const size_t pitch = size_t(desc.Width) * 4;
    std::vector<uint8_t> pixels(pitch * desc.Height);
    context->CopyResource(staging.Get(), target);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Readback");
    for (size_t row = 0; row < desc.Height; ++row)
        std::memcpy(pixels.data() + row * pitch, static_cast<uint8_t*>(mapped.pData) + row * mapped.RowPitch, pitch);
    context->Unmap(staging.Get(), 0);
    return pixels;
}

std::vector<uint8_t> D3D11Renderer::ReadRgba8() {
    impl_->Flush();
    return ReadPixels(impl_->target.Get(), impl_->staging);
}

std::vector<uint8_t> D3D11Renderer::ReadSnapshot(const GpuTexture& image) {
    if (!image.snapshot) throw std::invalid_argument("Expected EFB snapshot");
    ComPtr<ID3D11Texture2D> staging;
    return ReadPixels(image.snapshot.Get(), staging);
}
}
