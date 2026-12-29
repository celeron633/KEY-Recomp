// SPDX-License-Identifier: GPL-3.0-only
#include "renderer_impl.h"
#include "motion_shader.h"
#include <cstring>
#include <stdexcept>
#include <string>

namespace key::gx {
using dx11::Check;
using dx11::Surface;

Surface D3D11Renderer::Impl::CreateSurface(UINT w, UINT h, DXGI_FORMAT format) {
    Surface image;
    image.width = w;
    image.height = h;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = w;
    desc.Height = h;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = format;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    Check(device->CreateTexture2D(&desc, nullptr, &image.texture), "Create copy texture");
    Check(device->CreateShaderResourceView(image.texture.Get(), nullptr, &image.view), "Bind copy texture");
    Check(device->CreateUnorderedAccessView(image.texture.Get(), nullptr, &image.output), "Bind copy output");
    return image;
}

void D3D11Renderer::Impl::InitEfb() {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width * quality.scale;
    desc.Height = height * quality.scale;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (quality.samples > 1) {
        for (auto format : {desc.Format, DXGI_FORMAT_D32_FLOAT}) {
            UINT levels = 0;
            Check(device->CheckMultisampleQualityLevels(format, quality.samples, &levels), "Check MSAA support");
            if (!levels) throw std::runtime_error("4x MSAA unavailable for EFB color or depth");
        }
        Check(device->CreateTexture2D(&desc, nullptr, &resolved), "Create MSAA resolve texture");
        desc.SampleDesc.Count = quality.samples;
        desc.BindFlags = 0;
    }
    desc.BindFlags |= D3D11_BIND_RENDER_TARGET;
    Check(device->CreateTexture2D(&desc, nullptr, &target), "Create render target");
    Check(device->CreateRenderTargetView(target.Get(), nullptr, &view), "Create RTV");
    if (!resolved) resolved = target;
    Check(device->CreateShaderResourceView(resolved.Get(), nullptr, &source), "Create EFB source");
    ComputeShader("CopyOpaque", copyOpaque);
    ComputeShader("ComposePrefix", composePrefix);
    if (quality.scale > 1) {
        native = CreateSurface(width, height);
        ComputeShader("Downsample", downsample);
    }
    auto z = desc;
    z.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    z.Format = DXGI_FORMAT_D32_FLOAT;
    ComPtr<ID3D11Texture2D> depth;
    Check(device->CreateTexture2D(&z, nullptr, &depth), "Create depth buffer");
    Check(device->CreateDepthStencilView(depth.Get(), nullptr, &depthView), "Create depth view");
    if (motionMode != MotionMode::Off) InitMotion();
    BindTargets();
    D3D11_VIEWPORT viewport{0,0,float(desc.Width),float(desc.Height),0,1};
    context->RSSetViewports(1, &viewport);
}

void D3D11Renderer::Impl::InitMotion() {
    D3D11_TEXTURE2D_DESC desc{};
    target->GetDesc(&desc);
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> vectors;
    Check(device->CreateTexture2D(&desc, nullptr, &vectors), "Create GX motion buffer");
    Check(device->CreateRenderTargetView(vectors.Get(), nullptr, &motionTarget), "Create GX motion RTV");
    Check(device->CreateShaderResourceView(vectors.Get(), nullptr, &motionSource), "Create GX motion SRV");
    auto groups = desc;
    groups.Width = MotionGroups{}.size();
    groups.Height = groups.SampleDesc.Count = 1;
    groups.Format = DXGI_FORMAT_R8_UINT;
    groups.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    Check(device->CreateTexture2D(&groups, nullptr, &groupFlags), "Create GX group flags");
    Check(device->CreateShaderResourceView(groupFlags.Get(), nullptr, &groupView), "Create GX group SRV");
    ResetMotion();
}

void D3D11Renderer::Impl::SwitchMotion(bool enabled) {
    if (motionMode == MotionMode::Debug || bool(motionTarget) == enabled) return;
    Flush();
    if (enabled) {
        try {
            InitMotion();
            SelectShaders(true);
        } catch (...) {
            motionTarget.Reset();
            motionSource.Reset();
            groupFlags.Reset();
            groupView.Reset();
            throw;
        }
    } else {
        SelectShaders(false);
        motionTarget.Reset();
        motionSource.Reset();
        groupFlags.Reset();
        groupView.Reset();
    }
    // Both IA streams must start at the same base vertex after a switch.
    vertexStream = {};
    motionStream = {};
    ID3D11Buffer* empty[2]{};
    UINT zero[2]{};
    context->IASetVertexBuffers(0,2,empty,zero,zero);
    motionMode = enabled ? MotionMode::Geometry : MotionMode::Off;
    BindTargets();
}

void D3D11Renderer::Impl::BindTargets() {
    ID3D11RenderTargetView* targets[]{view.Get(),motionTarget.Get()};
    context->OMSetRenderTargets(motionTarget ? 2 : 1, targets, depthView.Get());
}

void D3D11Renderer::Impl::BindMotionInputs() {
    ID3D11ShaderResourceView* views[]{nullptr,nullptr,groupView.Get()};
    views[quality.samples == 4] = motionSource.Get();
    context->CSSetShaderResources(4, 3, views);
}

void D3D11Renderer::Impl::ResetMotion() {
    constexpr float zero[4]{};
    context->ClearRenderTargetView(motionTarget.Get(),zero);
    constexpr MotionGroups empty{};
    context->UpdateSubresource(groupFlags.Get(),0,nullptr,empty.data(),empty.size(),0);
}

void D3D11Renderer::SetMotionGroups(const MotionGroups& valid) {
    if (!impl_->motionTarget) throw std::logic_error("GX motion disabled");
    impl_->context->UpdateSubresource(impl_->groupFlags.Get(),0,nullptr,valid.data(),valid.size(),0);
}

ID3D11Texture2D* D3D11Renderer::Impl::Visualize(UINT w, UINT h) {
    if (!motionTarget) throw std::logic_error("GX motion disabled");
    Flush();
    if (!visualize) {
        std::string shader = quality.samples == 4 ? "#define MSAA 1\n" : "#define MSAA 0\n";
        shader += "#define EFB_SCALE " + std::to_string(quality.scale) + "\n";
        shader += dx11::motionShader;
        shader += dx11::motionDebugShader;
        ComputeShader("Visualize",visualize,shader.c_str());
    }
    if (debugImage.width != w || debugImage.height != h) debugImage = CreateSurface(w,h);
    context->OMSetRenderTargets(0,nullptr,nullptr);
    BindMotionInputs();
    Dispatch(visualize.Get(),nullptr,debugImage);
    return debugImage.texture.Get();
}

void D3D11Renderer::Impl::Resolve() {
    Flush();
    if (resolveDirty && quality.samples > 1)
        context->ResolveSubresource(resolved.Get(), 0, target.Get(), 0, DXGI_FORMAT_R8G8B8A8_UNORM);
    resolveDirty = false;
}

void D3D11Renderer::Impl::Dispatch(ID3D11ComputeShader* shader, ID3D11ShaderResourceView* input, const Surface& dest,
                                   ID3D11ShaderResourceView* previous) {
    // A recycled snapshot may still be bound by the preceding GX draw.
    ID3D11ShaderResourceView* empty[TextureSlots]{};
    ID3D11UnorderedAccessView* none = nullptr;
    context->PSSetShaderResources(0, TextureSlots, empty);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->CSSetShader(shader, nullptr, 0);
    ID3D11ShaderResourceView* inputs[]{input, previous};
    context->CSSetShaderResources(0, 2, inputs);
    context->CSSetUnorderedAccessViews(0, 1, dest.output.GetAddressOf(), nullptr);
    context->Dispatch((dest.width+7)/8, (dest.height+7)/8, 1);
    context->CSSetShaderResources(0, 2, empty);
    context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    if (shader == visualize.Get()) context->CSSetShaderResources(4,3,empty);
    BindTargets();
}

ID3D11Texture2D* D3D11Renderer::Impl::NativePixels() {
    Resolve();
    if (quality.scale == 1) return resolved.Get();
    if (nativeDirty) Dispatch(downsample.Get(), source.Get(), native);
    nativeDirty = false;
    return native.texture.Get();
}

void D3D11Renderer::Clear(const std::array<float,4>& color) {
    impl_->Flush();
    impl_->context->ClearDepthStencilView(impl_->depthView.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    impl_->context->ClearRenderTargetView(impl_->view.Get(), color.data());
    if (impl_->motionTarget) impl_->ResetMotion();
    impl_->resolveDirty = impl_->nativeDirty = true;
}

std::shared_ptr<GpuTexture> D3D11Renderer::Impl::AcquireSnapshot(UINT w, UINT h, bool scaled) {
    for (const auto& slot : snapshots) {
        if (slot.use_count() == 1 && slot->nativeView.use_count() <= 1 &&
            slot->snapshot.width == w && slot->snapshot.height == h &&
            bool(slot->scaled.texture) == scaled) return slot;
    }
    auto image = std::make_shared<GpuTexture>();
    image->snapshot = CreateSurface(w, h);
    if (scaled) {
        image->scaled = CreateSurface(w * quality.scale, h * quality.scale);
        // Delayed sampling must see the same native texels as a RAM round trip.
        // A queued draw holding this view also pins the pool slot above.
        image->nativeView = std::make_shared<GpuTexture>();
        image->nativeView->view = image->snapshot.view;
    }
    image->view = scaled ? image->scaled.view : image->snapshot.view;
    if (snapshots.size() < 12) snapshots.push_back(image);
    return image;
}

std::shared_ptr<GpuTexture> D3D11Renderer::NativeView(const std::shared_ptr<GpuTexture>& image) {
    return image->nativeView ? image->nativeView : image;
}

std::shared_ptr<GpuTexture> D3D11Renderer::ComposePrefix(const GpuTexture& half, const GpuTexture& previous) {
    auto& gpu = *impl_;
    // Dispatch clears PS bindings. Submit the previous batch first, including
    // draws that still reference the immutable texture supplying the tail.
    gpu.Flush();
    auto image = gpu.AcquireSnapshot(gpu.width, gpu.height, false);
    gpu.Dispatch(gpu.composePrefix.Get(), half.snapshot.view.Get(), image->snapshot, previous.view.Get());
    return image;
}

std::shared_ptr<GpuTexture> D3D11Renderer::Snapshot(bool halfScale, bool opaque) {
    auto& gpu = *impl_;
    if (halfScale && (!opaque || (gpu.width | gpu.height) & 1))
        throw std::invalid_argument("Unsupported half-scale snapshot");
    const auto w = gpu.width >> halfScale, h = gpu.height >> halfScale;
    const bool scaled = opaque && gpu.quality.scale > 1;
    auto* native = gpu.NativePixels();
    auto image = gpu.AcquireSnapshot(w, h, scaled);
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

std::vector<uint8_t> D3D11Renderer::ReadMotionDebug() {
    ComPtr<ID3D11Texture2D> staging;
    return ReadPixels(impl_->Visualize(impl_->width, impl_->height), staging);
}

std::vector<uint8_t> D3D11Renderer::ReadSnapshot(const GpuTexture& image) {
    if (!image.snapshot.texture) throw std::invalid_argument("Expected EFB snapshot");
    ComPtr<ID3D11Texture2D> staging;
    return ReadPixels(image.snapshot.texture.Get(), staging);
}
}
