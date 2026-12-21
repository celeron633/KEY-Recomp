// SPDX-License-Identifier: GPL-3.0-only
#include "gx/d3d11_renderer.h"
#include "shader_source.h"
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

ComPtr<ID3DBlob> Compile(const char* entry, const char* profile, const char* stages = "8", bool indirect=false) {
    ComPtr<ID3DBlob> code, errors;
    const D3D_SHADER_MACRO defines[]{{"TEV_LIMIT",stages}, {"INDIRECT",indirect ? "1" : "0"}, {nullptr,nullptr}};
    HRESULT hr = D3DCompile(dx11::shader, sizeof(dx11::shader)-1, "gx", defines, nullptr, entry,
                           profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (FAILED(hr) && errors) throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
    Check(hr, "D3DCompile");
    return code;
}

constexpr UINT DirectStride = 12;
constexpr UINT TextureSlots = MaxTevStages+MaxIndirectStages;
static_assert(TextureSlots==12 && sizeof(IndirectParameters)==320);
static_assert(MaxTevStages == 8 && sizeof(ScreenVertex) == 112);
static_assert(offsetof(TevParameters, alphaTest) == 320 && offsetof(TevParameters, swapTables) == 324 &&
              sizeof(TevParameters) == 336);
}

struct Surface {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    ComPtr<ID3D11UnorderedAccessView> output;
    uint32_t width{}, height{};
};

struct GpuTexture {
    ComPtr<ID3D11ShaderResourceView> view;
    Surface snapshot, scaled;
};

struct D3D11Renderer::Impl {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> target, resolved, staging;
    ComPtr<ID3D11ShaderResourceView> source;
    ComPtr<ID3D11ComputeShader> copyOpaque, downsample, resample, fxaa;
    RenderQuality quality;
    Surface native, resized, filtered;
    bool resolveDirty = true, nativeDirty = true;
    std::vector<std::shared_ptr<GpuTexture>> snapshots;
    ComPtr<ID3D11RenderTargetView> view;
    ComPtr<ID3D11Buffer> buffer;
    ComPtr<ID3D11PixelShader> pixel;
    std::array<ComPtr<ID3D11PixelShader>,3> modulate;
    ComPtr<ID3D11PixelShader> indirectShader;
    ComPtr<ID3D11Buffer> indirectUniforms;
    ComPtr<ID3D11Buffer> uniforms;
    ComPtr<ID3D11DepthStencilView> depthView;
    std::array<ComPtr<ID3D11RasterizerState>,3> rasterizers;
    std::unordered_map<unsigned,ComPtr<ID3D11BlendState>> blends;
    std::unordered_map<unsigned,ComPtr<ID3D11DepthStencilState>> depths;
    std::unordered_map<unsigned,ComPtr<ID3D11SamplerState>> samplers;
    ComPtr<IDXGISwapChain> swap;
    HWND window{};
    Overlay overlay;
    UINT backWidth{}, backHeight{};
    UINT syncInterval = 1;
    uint32_t width, height;
    UINT capacity = 0, cursor = 0;
    std::vector<ScreenVertex> batch;
    GxDrawState batchState;
    RendererStats stats;

    void ComputeShader(const char* entry, ComPtr<ID3D11ComputeShader>& shader) {
        const auto code = Compile(entry, "cs_5_0");
        Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader), entry);
    }

    Surface CreateSurface(UINT w, UINT h) {
        Surface image;
        image.width = w;
        image.height = h;
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        Check(device->CreateTexture2D(&desc, nullptr, &image.texture), "Create copy texture");
        Check(device->CreateShaderResourceView(image.texture.Get(), nullptr, &image.view), "Bind copy texture");
        Check(device->CreateUnorderedAccessView(image.texture.Get(), nullptr, &image.output), "Bind copy output");
        return image;
    }

    Impl(uint32_t w, uint32_t h, Adapter adapter, RenderQuality q) : quality(q), width(w), height(h) {
        if (!q.Valid() || !w || !h || std::max(w, h) > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION / q.scale)
            throw std::invalid_argument("Invalid EFB size, resolution scale or MSAA sample count");
        constexpr D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        const auto driver = adapter == Adapter::Warp ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE;
        Check(D3D11CreateDevice(nullptr, driver, nullptr, 0, &level, 1, D3D11_SDK_VERSION,
                               &device, nullptr, &context), "D3D11CreateDevice");
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w * q.scale;
        desc.Height = h * q.scale;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (q.samples > 1) {
            for (auto format : {desc.Format, DXGI_FORMAT_D32_FLOAT}) {
                UINT levels = 0;
                Check(device->CheckMultisampleQualityLevels(format, q.samples, &levels), "Check MSAA support");
                if (!levels) throw std::runtime_error("4x MSAA unavailable for EFB color or depth");
            }
            Check(device->CreateTexture2D(&desc, nullptr, &resolved), "Create MSAA resolve texture");
            desc.SampleDesc.Count = q.samples;
            desc.BindFlags = 0;
        }
        desc.BindFlags |= D3D11_BIND_RENDER_TARGET;
        Check(device->CreateTexture2D(&desc, nullptr, &target), "Create render target");
        Check(device->CreateRenderTargetView(target.Get(), nullptr, &view), "Create RTV");
        if (!resolved) resolved = target;
        Check(device->CreateShaderResourceView(resolved.Get(), nullptr, &source), "Create EFB source");
        ComputeShader("CopyOpaque", copyOpaque);
        if (q.scale > 1) {
            native = CreateSurface(w, h);
            ComputeShader("Downsample", downsample);
        }
        auto z = desc;
        z.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        z.Format = DXGI_FORMAT_D32_FLOAT;
        ComPtr<ID3D11Texture2D> depth;
        Check(device->CreateTexture2D(&z, nullptr, &depth), "Create depth buffer");
        Check(device->CreateDepthStencilView(depth.Get(), nullptr, &depthView), "Create depth view");
        context->OMSetRenderTargets(1, view.GetAddressOf(), depthView.Get());
        D3D11_VIEWPORT viewport{0,0,float(desc.Width),float(desc.Height),0,1};
        context->RSSetViewports(1, &viewport);
        D3D11_RASTERIZER_DESC raster{};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.DepthClipEnable = TRUE;
        raster.MultisampleEnable = q.samples > 1;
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
        // Keep the direct variants small and avoid compiling on the first
        // in-game draw that uses indirect texture coordinates.
        constexpr const char* limits[]{"1","2","8"};
        for (size_t i = 0; i < modulate.size(); ++i) {
            const auto tex = Compile("Modulate", "ps_5_0", limits[i]);
            Check(device->CreatePixelShader(tex->GetBufferPointer(), tex->GetBufferSize(), nullptr, &modulate[i]),
                  "Create textured PS");
        }
        const auto ind=Compile("Modulate","ps_5_0","8",true);
        Check(device->CreatePixelShader(ind->GetBufferPointer(),ind->GetBufferSize(),nullptr,&indirectShader),
              "Create indirect PS");
        D3D11_BUFFER_DESC params{};
        params.ByteWidth = sizeof(TevParameters);
        params.Usage = D3D11_USAGE_DEFAULT;
        params.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        Check(device->CreateBuffer(&params, nullptr, &uniforms), "Create TEV constants");
        context->PSSetConstantBuffers(0, 1, uniforms.GetAddressOf());
        params.ByteWidth=sizeof(IndirectParameters);
        Check(device->CreateBuffer(&params, nullptr, &indirectUniforms), "Create indirect constants");
        context->PSSetConstantBuffers(1, 1, indirectUniforms.GetAddressOf());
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
        ID3D11ShaderResourceView* srvs[TextureSlots]{};
        ID3D11SamplerState* filters[TextureSlots]{};
        for (unsigned i=0; i<MaxTevStages; ++i) {
            if (!state.tev.stages[i][3]) break;
            if (state.images[i]) srvs[i] = state.images[i]->view.Get();
            filters[i] = Sampler(state.modes[i]);
        }
        if (const auto& ind=state.indirect) {
            context->PSSetShader(indirectShader.Get(),nullptr,0);
            context->UpdateSubresource(indirectUniforms.Get(),0,nullptr,&ind->params,0,0);
            for (unsigned i=0; i<MaxIndirectStages; ++i) {
                if (!ind->images[i]) continue;
                srvs[MaxTevStages+i]=ind->images[i]->view.Get();
                filters[MaxTevStages+i]=Sampler(ind->modes[i]);
            }
        } else {
            const auto& stages=state.tev.stages;
            const auto variant = !stages[1][3] ? 0 : !stages[2][3] ? 1 : 2;
            context->PSSetShader(modulate[variant].Get(), nullptr, 0);
        }
        context->PSSetShaderResources(0, TextureSlots, srvs);
        context->PSSetSamplers(0, TextureSlots, filters);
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
        resolveDirty = nativeDirty = true;
        ++stats.draws;
        cursor += count;
    }

    bool Matches(const GxDrawState& state) const {
        // Compare float bit patterns and exclude the constant buffer's tail padding.
        constexpr auto bytes = offsetof(TevParameters, swapTables) + sizeof(uint32_t);
        return state.cull == batchState.cull && state.blend == batchState.blend &&
               state.depth == batchState.depth && state.images == batchState.images &&
               state.modes == batchState.modes && !std::memcmp(&state.tev, &batchState.tev, bytes) &&
               (state.indirect==batchState.indirect || (state.indirect && batchState.indirect &&
                                                        *state.indirect==*batchState.indirect));
    }

    void Flush() {
        if (batch.empty()) return;
        Draw(batch);
        batch.clear();
        batchState.images = {};
        batchState.indirect.reset();
    }

    void Resolve() {
        Flush();
        if (resolveDirty && quality.samples > 1)
            context->ResolveSubresource(resolved.Get(), 0, target.Get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
        resolveDirty = false;
    }

    void Dispatch(ID3D11ComputeShader* shader, ID3D11ShaderResourceView* input, const Surface& dest) {
        // A recycled snapshot may still be bound by the preceding GX draw.
        ID3D11ShaderResourceView* empty[TextureSlots]{};
        ID3D11UnorderedAccessView* none = nullptr;
        context->PSSetShaderResources(0, TextureSlots, empty);
        context->OMSetRenderTargets(0, nullptr, nullptr);
        context->CSSetShader(shader, nullptr, 0);
        context->CSSetShaderResources(0, 1, &input);
        context->CSSetUnorderedAccessViews(0, 1, dest.output.GetAddressOf(), nullptr);
        context->Dispatch((dest.width+7)/8, (dest.height+7)/8, 1);
        context->CSSetShaderResources(0, 1, empty);
        context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
        context->OMSetRenderTargets(1, view.GetAddressOf(), depthView.Get());
    }

    ID3D11Texture2D* NativePixels() {
        Resolve();
        if (quality.scale == 1) return resolved.Get();
        if (nativeDirty) Dispatch(downsample.Get(), source.Get(), native);
        nativeDirty = false;
        return native.texture.Get();
    }

    void Append(std::span<const ScreenVertex> vertices, const GxDrawState& state) {
        if (vertices.empty() || state.cull == CullMode::All) return;
        if (vertices.size() % 3) throw std::invalid_argument("Incomplete GX triangle");
        constexpr size_t limit = 8192;
        if (!batch.empty() && (batch.size() + vertices.size() > limit || !Matches(state))) Flush();
        if (batch.empty()) {
            // Bind while the originating FIFO command still owns diagnostics.
            context->RSSetState(rasterizers.at(static_cast<size_t>(state.cull)).Get());
            Bind(state);
            if (vertices.size() >= limit) return Draw(vertices);
            batchState = state;
        }
        batch.insert(batch.end(), vertices.begin(), vertices.end());
    }
};

D3D11Renderer::D3D11Renderer(uint32_t width, uint32_t height, Adapter adapter, RenderQuality quality)
    : impl_(std::make_unique<Impl>(width, height, adapter, quality)) {}
D3D11Renderer::~D3D11Renderer() = default;
uint32_t D3D11Renderer::Width() const { return impl_->width; }
uint32_t D3D11Renderer::Height() const { return impl_->height; }
RendererStats D3D11Renderer::Stats() const { return impl_->stats; }

void D3D11Renderer::Clear(const std::array<float,4>& color) {
    impl_->Flush();
    impl_->context->ClearDepthStencilView(impl_->depthView.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    impl_->context->ClearRenderTargetView(impl_->view.Get(), color.data());
    impl_->resolveDirty = impl_->nativeDirty = true;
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
    impl_->ComputeShader("Resample", impl_->resample);
    if (impl_->quality.fxaa) impl_->ComputeShader("Fxaa", impl_->fxaa);
    auto* linearClamp = impl_->Sampler(16);
    impl_->context->CSSetSamplers(0, 1, &linearClamp);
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
    impl_->window = desc.OutputWindow;
    impl_->backWidth = desc.BufferDesc.Width;
    impl_->backHeight = desc.BufferDesc.Height;
    impl_->syncInterval = vsync ? 1 : 0;
}

void D3D11Renderer::SetOverlay(Overlay overlay) {
    impl_->overlay = std::move(overlay);
}

void D3D11Renderer::Present() {
    if (!impl_->swap) {
        // Headless playback has no DXGI Present to submit the command
        // buffer. Submit once per XFB before the next vertex map stalls.
        impl_->Flush();
        impl_->context->Flush();
        return;
    }
    auto& gpu = *impl_;
    gpu.Resolve();
    UINT w = gpu.width, h = gpu.height;
    if (gpu.overlay || gpu.quality.scale > 1 || gpu.quality.fxaa) {
        RECT rect{};
        if (GetClientRect(gpu.window, &rect) && rect.right > 0 && rect.bottom > 0) {
            w = rect.right;
            h = rect.bottom;
        }
    }
    if (w != gpu.backWidth || h != gpu.backHeight) {
        Check(gpu.swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0), "Resize presentation surface");
        gpu.backWidth = w;
        gpu.backHeight = h;
    }
    ComPtr<ID3D11Texture2D> back;
    Check(gpu.swap->GetBuffer(0, IID_PPV_ARGS(&back)), "Acquire back buffer");
    auto* pixels = gpu.resolved.Get();
    auto* input = gpu.source.Get();
    if (w != gpu.width * gpu.quality.scale || h != gpu.height * gpu.quality.scale) {
        if (gpu.resized.width != w || gpu.resized.height != h)
            gpu.resized = gpu.CreateSurface(w, h);
        gpu.Dispatch(gpu.resample.Get(), input, gpu.resized);
        pixels = gpu.resized.texture.Get();
        input = gpu.resized.view.Get();
    }
    if (gpu.quality.fxaa) {
        if (gpu.filtered.width != w || gpu.filtered.height != h)
            gpu.filtered = gpu.CreateSurface(w, h);
        gpu.Dispatch(gpu.fxaa.Get(), input, gpu.filtered);
        pixels = gpu.filtered.texture.Get();
    }
    gpu.context->CopyResource(back.Get(), pixels);
    if (gpu.overlay) {
        ComPtr<ID3D11RenderTargetView> view;
        Check(gpu.device->CreateRenderTargetView(back.Get(), nullptr, &view), "Create overlay target");
        gpu.context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
        gpu.overlay(gpu.context.Get(), w, h);
        gpu.context->OMSetRenderTargets(1, gpu.view.GetAddressOf(), gpu.depthView.Get());
    }
    Check(impl_->swap->Present(impl_->syncInterval, 0), "Present GX display copy");
}

std::shared_ptr<GpuTexture> D3D11Renderer::Snapshot(bool halfScale, bool opaque) {
    auto& gpu = *impl_;
    if (halfScale && (!opaque || (gpu.width | gpu.height) & 1))
        throw std::invalid_argument("Unsupported half-scale snapshot");
    const auto w = gpu.width >> halfScale, h = gpu.height >> halfScale;
    const bool scaled = opaque && gpu.quality.scale > 1;
    auto* native = gpu.NativePixels();
    std::shared_ptr<GpuTexture> image;
    for (const auto& slot : gpu.snapshots) {
        if (slot.use_count() == 1 && slot->snapshot.width == w && slot->snapshot.height == h &&
            bool(slot->scaled.texture) == scaled) {
            image = slot;
            break;
        }
    }
    if (!image) {
        image = std::make_shared<GpuTexture>();
        image->snapshot = gpu.CreateSurface(w, h);
        if (scaled) image->scaled = gpu.CreateSurface(w * gpu.quality.scale, h * gpu.quality.scale);
        image->view = scaled ? image->scaled.view : image->snapshot.view;
        if (gpu.snapshots.size() < 12) gpu.snapshots.push_back(image);
    }
    if (!opaque) {
        gpu.context->CopyResource(image->snapshot.texture.Get(), native);
    } else {
        // Direct GX sampling keeps the extra detail. RAM still sees the same
        // order of averaging and rounding as a synchronous texture copy.
        if (scaled) gpu.Dispatch(gpu.copyOpaque.Get(), gpu.source.Get(), image->scaled);
        gpu.Dispatch(gpu.copyOpaque.Get(), scaled ? gpu.native.view.Get() : gpu.source.Get(), image->snapshot);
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
    return ReadPixels(impl_->NativePixels(), impl_->staging);
}

std::vector<uint8_t> D3D11Renderer::ReadSnapshot(const GpuTexture& image) {
    if (!image.snapshot.texture) throw std::invalid_argument("Expected EFB snapshot");
    ComPtr<ID3D11Texture2D> staging;
    return ReadPixels(image.snapshot.texture.Get(), staging);
}
}
