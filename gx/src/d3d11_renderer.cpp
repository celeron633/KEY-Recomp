// SPDX-License-Identifier: GPL-3.0-only
#include "gx/d3d11_renderer.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <bit>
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
struct Vertex { float4 pos : SV_POSITION; float4 color : COLOR0; };
Vertex VS(float2 pos : POSITION, float4 color : COLOR0) {
    Vertex v;
    v.pos = float4(pos, 0, 1);
    v.color = color;
    return v;
}
float4 PS(Vertex v) : SV_TARGET { return v.color; }
)";

ComPtr<ID3DBlob> Compile(const char* entry, const char* profile) {
    ComPtr<ID3DBlob> code, errors;
    HRESULT hr = D3DCompile(shader, sizeof(shader)-1, "gx", nullptr, nullptr, entry,
                           profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &code, &errors);
    if (FAILED(hr) && errors) throw std::runtime_error(static_cast<const char*>(errors->GetBufferPointer()));
    Check(hr, "D3DCompile");
    return code;
}

struct Vertex { float x, y; uint8_t rgba[4]; };
static_assert(sizeof(Vertex) == 12);
}

struct D3D11Renderer::Impl {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11Texture2D> target, staging;
    ComPtr<ID3D11RenderTargetView> view;
    ComPtr<ID3D11Buffer> buffer;
    uint32_t width, height;
    UINT capacity = 0;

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
        desc.BindFlags = D3D11_BIND_RENDER_TARGET;
        Check(device->CreateTexture2D(&desc, nullptr, &target), "Create render target");
        Check(device->CreateRenderTargetView(target.Get(), nullptr, &view), "Create RTV");
        context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
        D3D11_VIEWPORT viewport{0,0,float(w),float(h),0,1};
        context->RSSetViewports(1, &viewport);
        D3D11_RASTERIZER_DESC raster{};
        raster.FillMode = D3D11_FILL_SOLID;
        raster.CullMode = D3D11_CULL_NONE;
        raster.DepthClipEnable = TRUE;
        ComPtr<ID3D11RasterizerState> state;
        Check(device->CreateRasterizerState(&raster, &state), "Create rasterizer");
        context->RSSetState(state.Get());

        const auto vs = Compile("VS","vs_5_0"), ps = Compile("PS","ps_5_0");
        ComPtr<ID3D11VertexShader> vertex;
        ComPtr<ID3D11PixelShader> pixel;
        Check(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &vertex), "Create VS");
        Check(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &pixel), "Create PS");
        context->VSSetShader(vertex.Get(), nullptr, 0);
        context->PSSetShader(pixel.Get(), nullptr, 0);
        const D3D11_INPUT_ELEMENT_DESC fields[]{
            {"POSITION",0,DXGI_FORMAT_R32G32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,8,D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        ComPtr<ID3D11InputLayout> input;
        Check(device->CreateInputLayout(fields, 2, vs->GetBufferPointer(), vs->GetBufferSize(), &input), "Create input layout");
        context->IASetInputLayout(input.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }

    void Draw(std::span<const uint8_t> bytes, UINT count) {
        if (!count) return;
        if (count > capacity) {
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = UINT(sizeof(Vertex)) * std::bit_ceil(count);
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            ComPtr<ID3D11Buffer> next;
            Check(device->CreateBuffer(&desc, nullptr, &next), "Create vertex buffer");
            buffer = std::move(next);
            capacity = desc.ByteWidth / sizeof(Vertex);
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        Check(context->Map(buffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped), "Map vertices");
        auto* out = static_cast<Vertex*>(mapped.pData);
        for (UINT i = 0; i < count; ++i) {
            const auto* p = bytes.data() + i * sizeof(Vertex);
            out[i].x = std::bit_cast<float>(GxBig32(p));
            out[i].y = std::bit_cast<float>(GxBig32(p + 4));
            std::memcpy(out[i].rgba, p + 8, 4);
        }
        context->Unmap(buffer.Get(), 0);
        const UINT stride = sizeof(Vertex), offset = 0;
        context->IASetVertexBuffers(0, 1, buffer.GetAddressOf(), &stride, &offset);
        context->Draw(count, 0);
    }
};

D3D11Renderer::D3D11Renderer(uint32_t width, uint32_t height, Adapter adapter)
    : impl_(std::make_unique<Impl>(width, height, adapter)) {}
D3D11Renderer::~D3D11Renderer() = default;

void D3D11Renderer::Clear(const std::array<float,4>& color) {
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
    if (count % 3 || packet.size() != 3 + count * sizeof(Vertex))
        throw std::runtime_error("Invalid triangle list");
    impl_->Draw(packet.subspan(3), count);
}

std::vector<uint8_t> D3D11Renderer::ReadRgba8() {
    auto& gpu = *impl_;
    if (!gpu.staging) {
        D3D11_TEXTURE2D_DESC desc{};
        gpu.target->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Check(gpu.device->CreateTexture2D(&desc, nullptr, &gpu.staging), "Create readback");
    }
    const size_t pitch = size_t(gpu.width) * 4;
    std::vector<uint8_t> pixels(pitch * gpu.height);
    gpu.context->CopyResource(gpu.staging.Get(), gpu.target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(gpu.context->Map(gpu.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Readback");
    for (size_t row = 0; row < gpu.height; ++row)
        std::memcpy(pixels.data() + row * pitch, static_cast<uint8_t*>(mapped.pData) + row * mapped.RowPitch, pitch);
    gpu.context->Unmap(gpu.staging.Get(), 0);
    return pixels;
}
}
