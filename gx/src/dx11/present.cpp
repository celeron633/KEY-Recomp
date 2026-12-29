// SPDX-License-Identifier: GPL-3.0-only
#include "renderer_impl.h"
#include <algorithm>
#include <utility>

namespace key::gx {
using dx11::Check;

void D3D11Renderer::AttachWindow(void* hwnd, bool vsync, DlssMode mode) {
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
    if (mode != DlssMode::Off) impl_->InitDlss(adapter.Get(), factory, mode);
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
        if (impl_->motionTarget) impl_->ResetMotion();
        impl_->context->Flush();
        return;
    }
    auto& gpu = *impl_;
    gpu.Resolve();
    UINT w = gpu.width, h = gpu.height;
    if (gpu.overlay || gpu.quality.scale > 1 || gpu.quality.fxaa || gpu.fsr1 || gpu.dlss || gpu.motionTarget) {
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
    auto* pixels = gpu.motionMode == MotionMode::Debug ? gpu.Visualize(w,h) :
                   gpu.dlss ? gpu.EvaluateDlss(w, h) : nullptr;
    if (!pixels) {
        pixels = gpu.resolved.Get();
        auto* input = gpu.source.Get();
        const auto pass = [&](ID3D11ComputeShader* shader, dx11::Surface& dest, UINT width, UINT height) {
            if (dest.width != width || dest.height != height) dest = gpu.CreateSurface(width, height);
            gpu.Dispatch(shader, input, dest);
            pixels = dest.texture.Get();
            input = dest.view.Get();
        };
        const UINT sw = gpu.width * gpu.quality.scale, sh = gpu.height * gpu.quality.scale;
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
    gpu.context->CopyResource(back.Get(), pixels);
    if (gpu.overlay) {
        ComPtr<ID3D11RenderTargetView> view;
        Check(gpu.device->CreateRenderTargetView(back.Get(), nullptr, &view), "Create overlay target");
        gpu.context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
        gpu.overlay(gpu.context.Get(), w, h);
        gpu.BindTargets();
    }
    if (gpu.motionTarget) gpu.ResetMotion();
    Check(impl_->swap->Present(impl_->syncInterval, 0), "Present GX display copy");
}
}
