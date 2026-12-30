// SPDX-License-Identifier: GPL-3.0-only
#include "gx/d3d11_renderer.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace key::gx;
using Microsoft::WRL::ComPtr;
using Pixels = std::vector<uint8_t>;

void Check(bool valid, const char* reason) {
    if (!valid) throw std::runtime_error(reason);
}

// Inspect the real swap-chain pixels at the point where the OSD would start.
Pixels ReadRed(ID3D11DeviceContext* ctx, UINT w, UINT h) {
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
    Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &staging)), "Staging texture");
    ctx->CopyResource(staging.Get(), back.Get());
    D3D11_MAPPED_SUBRESOURCE map{};
    Check(SUCCEEDED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map)), "Back buffer readback");
    Pixels red(w*h);
    for (UINT y = 0; y < h; ++y)
        for (UINT x = 0; x < w; ++x)
            red[y*w+x] = static_cast<uint8_t*>(map.pData)[y*map.RowPitch+x*4];
    ctx->Unmap(staging.Get(), 0);
    return red;
}

unsigned Partial(const Pixels& red) {
    unsigned count = 0;
    for (auto value : red) count += value != 0 && value != 255;
    return count;
}

void Motion(HWND window, Adapter adapter, unsigned samples) {
    D3D11Renderer renderer(32,32,adapter,{2,samples,false},MotionMode::Debug);
    SetWindowPos(window,nullptr,0,0,63,49,SWP_NOZORDER | SWP_NOACTIVATE);
    renderer.AttachWindow(window,false);
    Pixels red;
    renderer.SetOverlay([&](auto* ctx,unsigned w,unsigned h) { red = ReadRed(ctx,w,h); });
    GxDrawState state{};
    state.blend = 0x18;
    state.depth = 0x13;
    state.tev.stages[0] = {0x8FFFA,0x8FFD0,0,1};
    const std::array<uint8_t,4> white{255,255,255,255};
    ScreenVertex strip[]{{-1,1,white,.25f},{1,1,white,.25f},{-1,-1,white,.25f},{1,-1,white,.25f}};
    std::array<MotionVertex,4> motion;
    motion.fill({-2.f/32,2.f/32,1});
    renderer.Clear({0,0,0,1});
    renderer.DrawTriangles(strip,state,TriangleTopology::Strip,motion);
    for (auto& v : strip) v.z = .75f;
    renderer.DrawTriangles(strip,state,TriangleTopology::Strip);
    const auto native = renderer.ReadRgba8();
    const auto snapshot = renderer.Snapshot(false,false);
    Check(renderer.ReadMotionDebug()[0] == 8, "Motion before validation");
    MotionGroups groups{};
    groups[1] = 1;
    renderer.SetMotionGroups(groups);
    auto pixels = renderer.ReadMotionDebug();
    Check(pixels[0] == 191 && pixels[1] == 64 && pixels[2] >= 127 && pixels[2] <= 128,
          "Motion scale, sign or depth");
    renderer.SetMotionGroups({});
    Check(renderer.ReadMotionDebug()[0] == 8, "Late motion rejection");
    renderer.SetMotionGroups(groups);
    renderer.Present();
    Check(red.size() == 63*49 && red.front() == 191, "Motion debug presentation");
    Check(renderer.ReadMotionDebug()[0] == 8 && renderer.ReadRgba8() == native &&
          D3D11Renderer::ReadSnapshot(*snapshot) == native, "Stale motion or GX side effects");
    renderer.Clear({0,0,0,1});
    motion.fill({0,0,1});
    renderer.DrawTriangles(strip,state,TriangleTopology::Strip,motion);
    renderer.SetMotionGroups(groups);
    const auto stationary = renderer.ReadMotionDebug();
    Check(stationary[0] >= 127 && stationary[0] <= 128, "Valid stationary motion");
    state.depth = 0;
    state.blend = 0x4B9;
    auto filter = state;
    const auto image = renderer.Upload(1,1,white);
    const unsigned colors[]{0x08FFF8,0x0808EF,0x0808EF,0x0808EF,0x08FFF0,0x08F80F};
    for (unsigned i = 0; i < 6; ++i) {
        filter.tev.stages[i] = {colors[i],0x8FFD0,i,1};
        filter.images[i] = image;
    }
    renderer.DrawTriangles(strip,filter,TriangleTopology::Strip);
    Check(renderer.ReadMotionDebug() == stationary, "EFB filter replaced underlying motion");
    for (auto& v : strip) v.rgba[3] = 0;
    renderer.DrawTriangles(strip,state,TriangleTopology::Strip);
    Check(renderer.ReadMotionDebug() == stationary, "Invisible layer erased motion");
    for (auto& v : strip) v.rgba[3] = 100;
    renderer.DrawTriangles(strip,state,TriangleTopology::Strip,motion);
    Check(renderer.ReadMotionDebug()[0] == 8, "Mixed transparency accepted");
    state.blend = 0x18;
    renderer.DrawTriangles(strip,state,TriangleTopology::Strip,motion);
    renderer.DrawTriangles(strip,state,TriangleTopology::Strip);
    Check(renderer.ReadMotionDebug()[0] == 8, "Unknown opaque foreground exposed background motion");
}

void Dlss(HWND window, Adapter adapter, DlssMode reconstruction, unsigned samples, MotionMode mode = MotionMode::Off) {
    D3D11Renderer renderer(640,480,adapter,{2,samples,false},mode);
    renderer.AttachWindow(window, false, reconstruction);
    Pixels red;
    renderer.SetOverlay([&](auto* ctx, unsigned w, unsigned h) { red = ReadRed(ctx, w, h); });
    GxDrawState state{};
    state.blend = 0x18;
    state.depth = 0x13;
    state.tev.stages[0] = {0x8FFFA,0x8FFD0,0,1};
    const std::array<uint8_t,4> white{255,255,255,255};
    unsigned frames = 0;
    const bool dlaa = reconstruction == DlssMode::Dlaa;
    for (auto [w,h] : {std::pair{960,540}, dlaa ? std::pair{2560,1440} : std::pair{1920,1080},
                       std::pair{400,300}, std::pair{1281,721}}) {
        SetWindowPos(window, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        unsigned firstEdge = 0;
        for (int i = 0; i < 4; ++i) {
            renderer.Clear({0,0,0,1});
            const ScreenVertex triangle[]{{-1,1,white}, {1-.01f*i,1,white}, {-1,-1,white}};
            if (mode == MotionMode::Geometry) {
                const MotionVertex mv[]{{0,0,1},{.005f,0,1},{0,0,1}};
                renderer.DrawTriangles(triangle,state,TriangleTopology::List,mv);
                renderer.SetMotionGroups({0,1});
            } else renderer.DrawTriangles(triangle, state);
            auto native = renderer.ReadRgba8();
            renderer.Present();
            if (adapter == Adapter::Hardware && w >= 640) ++frames;
            Check(renderer.Stats().dlssFrames == frames, "Unexpected DLSS activation or fallback");
            Check(red.size() == w*h && red[(h/4)*w+w/4] > 220 && red[(3*h/4)*w+3*w/4] < 35,
                  "DLSS output extent or triangle");
            const auto row = red.begin() + (h/2)*w;
            const auto edge = std::count_if(row, row+w, [](uint8_t r) { return r > 127; });
            if (!i) firstEdge = edge;
            if (i == 3) Check(edge < firstEdge, "Stale frame after moving triangle");
            Check(native == renderer.ReadRgba8(), "DLSS changed EFB");
        }
    }
}

void LiveModes(HWND window, Adapter adapter) {
    SetWindowPos(window,nullptr,0,0,960,540,SWP_NOZORDER | SWP_NOACTIVATE);
    D3D11Renderer renderer(640,480,adapter,{1,1,true});
    renderer.AttachWindow(window,false);
    renderer.SetFsr1(true);
    Pixels red;
    renderer.SetOverlay([&](auto* ctx,unsigned w,unsigned h) { red = ReadRed(ctx,w,h); });
    GxDrawState state{};
    state.blend = 0x18;
    state.tev.stages[0] = {0x8FFFA,0x8FFD0,0,1};
    const std::array<uint8_t,4> white{255,255,255,255};
    const ScreenVertex triangle[]{{-1,1,white},{1,1,white},{-1,-1,white}};
    const MotionVertex mv[]{{0,0,1},{0,0,1},{0,0,1}};
    Pixels reference;
    const auto run = [&](DlssMode mode, bool geometry) {
        const bool active = adapter == Adapter::Hardware && mode != DlssMode::Off;
        const bool motion = renderer.SetDlss(mode,geometry);
        Check(motion == (active && geometry), "Live motion switch");
        renderer.Clear({0,0,0,1});
        if (motion) {
            renderer.DrawTriangles(triangle,state,TriangleTopology::List,mv);
            renderer.SetMotionGroups({0,1});
        } else renderer.DrawTriangles(triangle,state);
        renderer.Present();
        const auto info = renderer.Presentation();
        Check(info.outputWidth == 960 && info.outputHeight == 540 && info.geometry == motion,
              "Live presentation dimensions");
        Check(info.fxaa == !active && info.fsr1 == !active, "Live FXAA/FSR exclusion");
        Check(info.mode == (active ? mode : DlssMode::Off), "Wrong live mode");
        Check(info.status == (active ? DlssStatus::Active :
                             mode == DlssMode::Off ? DlssStatus::Off : DlssStatus::Unavailable), "Wrong live status");
        if (active) Check(info.inputWidth && info.inputHeight && (info.inputWidth == 960) == (mode == DlssMode::Dlaa),
                          "Wrong live internal dimensions");
        Check(red[50*960+50] > 220 && red[480*960+900] < 35, "Live output pixels");
        if (reference.empty()) reference = renderer.ReadRgba8();
        Check(renderer.ReadRgba8() == reference, "Mode switch changed EFB");
        return info.inputWidth;
    };
    run(DlssMode::Off,false);
    const auto quality = run(DlssMode::Quality,false);
    const auto balanced = run(DlssMode::Balanced,false);
    const auto performance = run(DlssMode::Performance,true);
    if (adapter == Adapter::Hardware) Check(quality > balanced && balanced > performance, "DLSS mode ratios");
    run(DlssMode::Dlaa,true);
    run(DlssMode::Dlaa,false);
    run(DlssMode::Off,false);
    run(DlssMode::Quality,true);
    run(DlssMode::Off,false);
}

Pixels Triangle(HWND window, Adapter adapter, RenderQuality quality) {
    constexpr unsigned size = 32;
    D3D11Renderer renderer(size, size, adapter, quality);
    const auto side = size * quality.scale;
    SetWindowPos(window, nullptr, 0, 0, side, side, SWP_NOZORDER | SWP_NOACTIVATE);
    renderer.AttachWindow(window, false);
    Pixels red;
    renderer.SetOverlay([&](auto* ctx, unsigned w, unsigned h) { red = ReadRed(ctx, w, h); });
    renderer.Clear({0,0,0,0});
    const std::array<uint8_t,4> white{255,255,255,0};
    const ScreenVertex triangle[]{{-1,1,white}, {1,1,white}, {-1,-1,white}};
    GxDrawState state{};
    state.blend = 0x18;
    state.tev.stages[0] = {0x8FFFA,0x8FFD0,0,1};
    renderer.DrawTriangles(triangle, state);
    // Present must flush and resolve a pending batch on its own. A later
    // native readback must preserve the scaled source for the next present.
    renderer.Present();
    const auto first = red;
    const auto native = renderer.ReadRgba8();
    Check(native.size() == size*size*4 && renderer.Width() == size && renderer.Height() == size, "GX extent");
    const auto xfb = renderer.Snapshot(false, false);
    renderer.Present();
    Check(red == first, "Presentation changed across native readback");
    Check(red.size() == side*side && red.front() == 255 && red.back() == 0, "Output extent or RGB with zero alpha");
    Check((quality.samples == 4 || quality.fxaa) ? Partial(red) >= size/2 : !Partial(red), "Edge coverage");
    Check(renderer.ReadRgba8() == native, "Presentation modified EFB");

    if (quality.scale == 1) {
        SetWindowPos(window, nullptr, 0, 0, 63, 49, SWP_NOZORDER | SWP_NOACTIVATE);
        renderer.Present();
        const auto bilinear = red;
        renderer.SetFsr1(true);
        renderer.Present();
        Check(red.size() == 63*49 && red.front() == 255 && red.back() == 0 &&
              red != bilinear && Partial(red), "FSR 1 upscale");
        const auto fsr = red;
        Check(renderer.ReadRgba8() == native && D3D11Renderer::ReadSnapshot(*xfb) == native, "FSR 1 changed GX pixels");
        renderer.SetFsr1(false);
        renderer.Present();
        Check(red == bilinear, "FSR 1 disable");
        renderer.SetFsr1(true);
        renderer.Present();
        Check(red == fsr, "FSR 1 re-enable");
        // A non-aligned window, >2x upscale, mixed axes, 1:1 and reduction.
        renderer.Clear({.4f,0,0,0});
        for (auto [w,h] : {std::pair{97,81}, {48,27}, {32,32}, {19,13}}) {
            SetWindowPos(window, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            renderer.Present();
            Check(red.size() == w*h && std::ranges::all_of(red, [](int r) { return r >= 101 && r <= 103; }),
                  "FSR 1 resize, border or brightness");
        }
        renderer.SetFsr1(false);
    }

    if (quality.scale > 1 && quality.samples == 1) {
        Check(native[4*(size-1)] > 0 && native[4*(size-1)] < 255, "Missing native box average");
        const auto full = red;
        state.images[0] = renderer.Snapshot(false, true);
        state.tev.stages[0] = {0x8FFF8,0x8FFC0,0,1};
        renderer.Clear({0,0,0,0});
        ScreenVertex quad[]{{-1,1}, {1,1}, {-1,-1}, {-1,-1}, {1,1}, {1,-1}};
        for (auto& v : quad) v.stq[0] = {(v.x+1)/2, (1-v.y)/2, 1};
        renderer.DrawTriangles(quad, state);
        renderer.Present();
        Check(red == full, "Direct texture copy lost scaled detail");
    }
    SetWindowPos(window, nullptr, 0, 0, 37, 29, SWP_NOZORDER | SWP_NOACTIVATE);
    renderer.Clear({.4f,0,0,0});
    renderer.Present();
    Check(red == Pixels(37*29,102), "Resize, constant brightness or stale resolve");
    SetWindowPos(window, nullptr, 0, 0, 84, 36, SWP_NOZORDER | SWP_NOACTIVATE);
    renderer.Present();
    Check(red == Pixels(84*36,102), "21:9 presentation must fill the client area");
    const auto tile = renderer.Upload(1,1,white);
    renderer.SetFrameBorder(16.f/9,tile);
    renderer.Present();
    Check(red.size() == 84*36 && red[0] == 255 && red[9] == 255 && red[10] == 102 &&
          red[73] == 102 && red[74] == 255 && red.back() == 255, "16:9 content or tile coverage");
    renderer.Present();
    Check(red == Pixels(84*36,102), "Border persisted into the next frame");
    SetWindowPos(window, nullptr, 0, 0, 85, 36, SWP_NOZORDER | SWP_NOACTIVATE);
    renderer.SetFrameBorder(16.f/9,tile);
    renderer.Present();
    Check(red.size() == 85*36 && red[9] == 255 && red[10] == 102 && red[73] == 102 &&
          red[74] == 255 && red.back() == 255, "Border resize with odd margin");
    Check(D3D11Renderer::ReadSnapshot(*xfb) == native, "XFB changed after clear");
    return native;
}
}

int main(int argc, char** argv) {
    const std::string_view option = argc == 2 ? argv[1] : "";
    if (argc > 2 || (argc == 2 && option != "--dlss" && option != "--dlaa" && option != "--hardware")) return 2;
    const auto adapter = argc == 2 ? Adapter::Hardware : Adapter::Warp;
    const auto window = CreateWindowW(L"STATIC", L"Quality", WS_POPUP, 0, 0, 32, 32, nullptr, nullptr, nullptr, nullptr);
    if (!window) return 1;
    int result = 0;
    try {
        if (option != "--hardware") LiveModes(window,adapter);
        if (option == "--dlss" || adapter == Adapter::Warp) Dlss(window,adapter,DlssMode::Quality,1);
        if (option == "--dlaa" || adapter == Adapter::Warp) Dlss(window,adapter,DlssMode::Dlaa,1);
        if (option == "--dlss") Dlss(window,adapter,DlssMode::Quality,4,MotionMode::Geometry);
        if (option == "--dlaa") Dlss(window,adapter,DlssMode::Dlaa,4,MotionMode::Geometry);
        Motion(window,adapter,1);
        Motion(window,adapter,4);
        const auto base = Triangle(window, adapter, {});
        Check(base == Triangle(window, adapter, {1,1,true}), "FXAA changed guest pixels");
        Check(base != Triangle(window, adapter, {1,4,false}), "MSAA did not affect coverage");
        Triangle(window, adapter, {2,1,false});
        Triangle(window, adapter, {8,4,true});
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }
    DestroyWindow(window);
    return result;
}
