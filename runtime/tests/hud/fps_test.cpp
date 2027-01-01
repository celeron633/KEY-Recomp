// SPDX-License-Identifier: GPL-3.0-only
#include "../../game/hud/fps.h"
#include "../../game/ui/renderer.h"
#include "gx/d3d11_renderer.h"
#define NOMINMAX
#include <d3d11.h>
#include <wrl/client.h>
#include <iostream>
#include <stdexcept>

namespace {
using namespace key::runtime;
void Check(bool valid, const char* message) {
    if (!valid) throw std::runtime_error(message);
}

void FrameRate(HWND window) {
    using namespace std::chrono_literals;
    FpsCounter counter;
    const FpsCounter::Clock::time_point start{};
    counter.Update(1000, start);
    counter.Update(1029, start + 490ms);
    Check(!counter.value, "Incomplete FPS interval");

    ImGuiRenderer ui;
    key::gx::D3D11Renderer renderer(64, 48, key::gx::Adapter::Warp);
    renderer.AttachWindow(window, false);
    renderer.Clear({0, 0, 0, 1});
    const auto before = renderer.ReadRgba8();
    renderer.SetOverlay([&](ID3D11DeviceContext* ctx, unsigned w, unsigned h) {
        using Microsoft::WRL::ComPtr;
        ui.Begin(ctx, w, h);
        counter.Draw();
        ui.End();
        ComPtr<ID3D11RenderTargetView> view;
        ctx->OMGetRenderTargets(1, &view, nullptr);
        ComPtr<ID3D11Resource> back;
        view->GetResource(&back);
        ComPtr<ID3D11Device> device;
        ctx->GetDevice(&device);
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "FPS staging texture");
        ctx->CopyResource(staging.Get(), back.Get());
        D3D11_MAPPED_SUBRESOURCE map{};
        Check(SUCCEEDED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map)), "FPS readback");
        unsigned lit = 0;
        for (unsigned y = 0; y < h; ++y) {
            const auto* row = static_cast<const uint8_t*>(map.pData) + y * map.RowPitch;
            for (unsigned x = 0; x < w; ++x) {
                if (row[x * 4 + 1] < 128) continue;
                Check(x > w * .88f && y < h * .1f, "FPS outside top right");
                ++lit;
            }
        }
        ctx->Unmap(staging.Get(), 0);
        Check(counter.value ? lit > 100 : !lit, "FPS visibility");
    });
    renderer.Present();
    counter.Update(1030, start + 500500us);
    Check(counter.value == 60, "59.94 FPS rounding");
    renderer.Present();
    Check(SetWindowPos(window, nullptr, 0, 0, 2560, 1080, SWP_NOACTIVATE | SWP_NOZORDER), "Ultrawide FPS resize");
    counter.Update(1102, start + 1000500us);
    Check(counter.value == 144, "Three-digit presentation rate");
    renderer.Present();
    Check(renderer.ReadRgba8() == before, "FPS contaminated EFB");
}
}

int main() {
    const auto window = CreateWindowW(L"STATIC", L"FPS test", WS_POPUP, 0, 0, 960, 540, nullptr, nullptr, nullptr, nullptr);
    if (!window) return 1;
    int result = 0;
    try {
        FrameRate(window);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    DestroyWindow(window);
    return result;
}
