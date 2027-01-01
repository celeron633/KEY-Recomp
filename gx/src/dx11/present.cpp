// SPDX-License-Identifier: GPL-3.0-only
#include "renderer_impl.h"
#include <algorithm>
#include <utility>
#include <iostream>

namespace key::gx {
using dx11::Check;

void D3D11Renderer::AttachWindow(void* hwnd, bool vsync, DlssMode mode) {
    impl_->ComputeShader("Resample", impl_->resample);
    if (impl_->quality.fxaa) impl_->ComputeShader("Fxaa", impl_->fxaa);
    auto* linearClamp = impl_->Sampler(16);
    impl_->context->CSSetSamplers(0, 1, &linearClamp);
    impl_->window = static_cast<HWND>(hwnd);
    impl_->syncInterval = vsync ? 1 : 0;
    impl_->requested = mode;
    impl_->requestedGeometry = impl_->motionMode == MotionMode::Geometry;
    impl_->CreateSwap(mode);
}

void D3D11Renderer::Impl::CreateSwap(DlssMode mode) {
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory> factory;
    Check(device.As(&dxgi), "Query DXGI device");
    Check(dxgi->GetAdapter(&adapter), "Query DXGI adapter");
    Check(adapter->GetParent(IID_PPV_ARGS(&factory)), "Query DXGI factory");
    if (mode != DlssMode::Off) {
        attempted = true;
        InitDlss(adapter.Get(), factory, mode);
        if (swap && !dlss) return; // Keep the working native chain on failure.
    }
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferDesc.Width = backWidth ? backWidth : width;
    desc.BufferDesc.Height = backHeight ? backHeight : height;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.OutputWindow = window;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (swap) {
        // First live opt-in needs a proxy chain for Streamline Present.
        // DXGI allows only one flip chain per HWND.
        swap.Reset();
        context->Flush();
    }
    const HRESULT hr = factory->CreateSwapChain(device.Get(), &desc, &swap);
    if (FAILED(hr) && dlss) {
        factory.Reset();
        dlss.reset();
        std::cerr << "[gx] Streamline swap chain unavailable, using standard presentation\n";
        return CreateSwap(DlssMode::Off);
    }
    Check(hr, "Create swap chain");
    Check(factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER), "Set window options");
    backWidth = desc.BufferDesc.Width;
    backHeight = desc.BufferDesc.Height;
}

bool D3D11Renderer::SetDlss(DlssMode mode, bool geometry) {
    auto& gpu = *impl_;
    if (gpu.motionMode == MotionMode::Debug) return true;
    geometry = geometry && mode != DlssMode::Off;
    if (mode != gpu.requested || geometry != gpu.requestedGeometry) {
        gpu.Flush();
        gpu.requested = mode;
        gpu.requestedGeometry = geometry;
        if (mode != DlssMode::Off && !gpu.attempted) gpu.CreateSwap(mode);
        if (gpu.dlss) gpu.ChangeDlss(mode,geometry);
    }
    return gpu.motionMode == MotionMode::Geometry;
}

PresentationInfo D3D11Renderer::Presentation() const { return impl_->presentation; }

void D3D11Renderer::SetOverlay(Overlay overlay) {
    impl_->overlay = std::move(overlay);
}

void D3D11Renderer::SetFrameBorder(float aspect, std::shared_ptr<GpuTexture> tile) {
    if (impl_->borderTile != tile) {
        impl_->borderTile = std::move(tile);
        impl_->border = {};
    }
    impl_->frameAspect = impl_->borderTile ? aspect : 0;
}

void D3D11Renderer::Present() {
    const float aspect = std::exchange(impl_->frameAspect,0.f);
    if (!impl_->swap) {
        // Headless playback has no DXGI Present to submit the command
        // buffer. Submit once per XFB before the next vertex map stalls.
        impl_->Flush();
        if (impl_->motionTarget) impl_->ResetMotion();
        impl_->context->Flush();
        return;
    }
    auto& gpu = *impl_;
    gpu.Resolve();
    UINT w = gpu.width, h = gpu.height;
    if (aspect > 0 || gpu.overlay || gpu.quality.scale > 1 || gpu.quality.fxaa || gpu.fsr1 ||
        (gpu.dlss && gpu.requested != DlssMode::Off) || gpu.motionTarget) {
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
    const UINT clientWidth = w;
    if (aspect > 0 && h * aspect < w) w = std::max(1u, UINT(h * aspect + .5f));
    const UINT sw = gpu.width * gpu.quality.scale, sh = gpu.height * gpu.quality.scale;
    auto& info = gpu.presentation;
    info = {DlssStatus::Off, DlssMode::Off, sw, sh, w, h};
    ID3D11Texture2D* pixels = nullptr;
    if (gpu.motionMode == MotionMode::Debug) {
        info.status = DlssStatus::MotionDebug;
        pixels = gpu.Visualize(w,h);
    } else if (gpu.requested != DlssMode::Off) {
        if (gpu.dlss) pixels = gpu.EvaluateDlss(w,h);
        else info.status = DlssStatus::Unavailable;
    }
    if (!pixels) {
        pixels = gpu.resolved.Get();
        auto* input = gpu.source.Get();
        const auto pass = [&](ID3D11ComputeShader* shader, dx11::Surface& dest, UINT width, UINT height) {
            if (dest.width != width || dest.height != height) dest = gpu.CreateSurface(width, height);
            gpu.Dispatch(shader, input, dest);
            pixels = dest.texture.Get();
            input = dest.view.Get();
        };
        info.fxaa = gpu.quality.fxaa;
        info.fsr1 = gpu.fsr1;
        // The 4:3 EFB can shrink on one axis and grow on the other. Keep EASU
        // within 1x..2x on each axis, and anti-alias before upscaling.
        const UINT iw = gpu.fsr1 ? std::clamp(sw, (w + 1) / 2, w) : w;
        const UINT ih = gpu.fsr1 ? std::clamp(sh, (h + 1) / 2, h) : h;
        if (iw != sw || ih != sh) pass(gpu.resample.Get(), gpu.resized, iw, ih);
        if (gpu.quality.fxaa) pass(gpu.fxaa.Get(), gpu.filtered, iw, ih);
        if (gpu.fsr1) {
            if (iw != w || ih != h) pass(gpu.easu.Get(), gpu.upscaled, w, h);
            pass(gpu.rcas.Get(), gpu.sharpened, w, h);
        }
    }
    if (w == clientWidth) {
        gpu.context->CopyResource(back.Get(), pixels);
    } else {
        if (gpu.border.width != clientWidth || gpu.border.height != h) {
            if (!gpu.tileShader) gpu.ComputeShader("TileBackground",gpu.tileShader);
            auto* wrap = gpu.Sampler(0x15);
            gpu.context->CSSetSamplers(1,1,&wrap);
            gpu.border = gpu.CreateSurface(clientWidth,h);
            gpu.Dispatch(gpu.tileShader.Get(),gpu.borderTile->view.Get(),gpu.border);
        }
        gpu.context->CopyResource(back.Get(),gpu.border.texture.Get());
        gpu.context->CopySubresourceRegion(back.Get(),0,(clientWidth-w)/2,0,0,pixels,0,nullptr);
    }
    if (gpu.overlay) {
        ComPtr<ID3D11RenderTargetView> view;
        Check(gpu.device->CreateRenderTargetView(back.Get(), nullptr, &view), "Create overlay target");
        gpu.context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
        gpu.overlay(gpu.context.Get(), clientWidth, h);
        gpu.BindTargets();
    }
    if (gpu.motionTarget) gpu.ResetMotion();
    Check(gpu.swap->Present(gpu.syncInterval, 0), "Present GX display copy");
    ++gpu.stats.presentations;
}
}
