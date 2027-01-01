// SPDX-License-Identifier: GPL-3.0-only
#include "window.h"
#include "runtime/rk5e01/ultrawide.h"
#include <algorithm>

namespace key::runtime {
namespace {
void ResizeClient(HWND window, int width, int height, UINT dpi) {
    RECT rect{0, 0, width, height};
    AdjustWindowRectExForDpi(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    SetWindowPos(window, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                 SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
}

LRESULT CALLBACK WindowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_DPICHANGED) {
        RECT rect = *reinterpret_cast<const RECT*>(lp);
        // A borderless window must still cover exactly one monitor after a DPI change.
        if (GetWindowLongPtrW(window, GWL_STYLE) & WS_POPUP) {
            MONITORINFO info{sizeof(info)};
            if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info))
                rect = info.rcMonitor;
        }
        SetWindowPos(window, nullptr, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    if (self && self->menu->Message(window, msg, wp, lp)) return 0;
    if (msg == WM_CLOSE || (msg == WM_KEYDOWN && wp == VK_ESCAPE && self && self->escapeExits)) {
        PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_MOUSELEAVE || msg == WM_SIZE) WpadMouse({}, false);
    if (self && (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP)) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
        RECT rect{};
        GetClientRect(window, &rect);
        const POINT point{short(LOWORD(lp)), short(HIWORD(lp))};
        // Invert the game projection only. ImGui handles client pixels above.
        if (PtInRect(&rect, point) && rect.right > 1 && rect.bottom > 1)
            WpadMouse(Pointer{(2.f * point.x / (rect.right - 1) - 1) / self->horizontalScale,
                              2.f * point.y / (rect.bottom - 1) - 1},
                      (wp & MK_LBUTTON) != 0);
        else
            WpadMouse({}, false);
        return 0;
    }
    if (msg == WM_KEYDOWN || msg == WM_KEYUP) {
        if (msg == WM_KEYUP || !(lp & (1u << 30))) WpadKey(uint32_t(wp), msg == WM_KEYDOWN);
        return 0;
    }
    return DefWindowProcW(window, msg, wp, lp);
}

}

Window::~Window() {
    if (hwnd) DestroyWindow(hwnd);
}

void Window::Open(GamepadInput& pad, Settings& active, const Settings& disk, const std::filesystem::path& file,
                  bool loadError) {
    ui.emplace();
    menu.emplace(pad, active, disk, file, loadError);
    WNDCLASSW wc{};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.lpszClassName = L"KEY-Recomp";
    if (!RegisterClassW(&wc)) throw std::runtime_error("Cannot register game window");
    wideWindow = active.ultrawide;
    hwnd = CreateWindowW(wc.lpszClassName, L"KEY-Recomp | RK5E01", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                         CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, wc.hInstance, nullptr);
    if (!hwnd) throw std::runtime_error("Cannot open game window");
    const auto dpi = GetDpiForWindow(hwnd);
    ResizeClient(hwnd, MulDiv(wideWindow ? 1260 : 960, dpi, USER_DEFAULT_SCREEN_DPI),
                 MulDiv(540, dpi, USER_DEFAULT_SCREEN_DPI), dpi);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    volume = active.volume;
    escapeExits = std::ranges::find(active.controls.keys, VK_ESCAPE) == active.controls.keys.end();
    ShowWindow(hwnd, SW_SHOW);
    Fullscreen(active.fullscreen);
    UpdateAspect(active.ultrawide);
}

void Window::UpdateAspect(bool ultrawide) {
    RECT client{};
    if (!GetClientRect(hwnd, &client) || !client.right || !client.bottom) return;
    if (!fullscreen && !IsZoomed(hwnd) && wideWindow != ultrawide) {
        ResizeClient(hwnd, MulDiv(client.bottom, ultrawide ? 21 : 16, 9), client.bottom, GetDpiForWindow(hwnd));
        wideWindow = ultrawide;
        GetClientRect(hwnd, &client);
    }
    horizontalScale = ultrawide ? rk5e01::HorizontalScale(client.right, client.bottom) : 1;
}

void Window::Fullscreen(bool enable) {
    if (enable == fullscreen) return;
    if (enable) {
        MONITORINFO info{sizeof(info)};
        if (!GetWindowPlacement(hwnd, &placement) ||
            !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info))
            return;
        const auto& r = info.rcMonitor;
        SetWindowLongPtrW(hwnd, GWL_STYLE, WS_VISIBLE | WS_POPUP);
        SetWindowPos(hwnd, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        SetWindowLongPtrW(hwnd, GWL_STYLE, WS_VISIBLE | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(hwnd, &placement);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOZORDER | SWP_NOMOVE | SWP_NOSIZE | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    }
    fullscreen = enable;
}

bool Window::Pump() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) return false;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return true;
}

bool Window::Frame(gx::D3D11Renderer& renderer, AudioOutput& audio, const Settings& active) {
    menu->Tick();
    renderer.SetFsr1(menu->Fsr1Enabled());
    const bool visible = menu->Visible();
    if (active.showFps && !visible)
        fps.Update(renderer.Stats().presentations, FpsCounter::Clock::now());
    else
        fps = {};
    const bool drawOverlay = visible || active.showFps;
    if (overlayEnabled != drawOverlay) {
        overlayEnabled = drawOverlay;
        if (overlayEnabled)
            renderer.SetOverlay([this, &renderer](auto* context, unsigned w, unsigned h) {
                ui->Begin(context, w, h);
                if (menu->Visible()) menu->Draw(renderer.Presentation());
                else fps.Draw();
                ui->End();
            });
        else
            renderer.SetOverlay({});
    }
    if (volume != menu->Volume()) {
        volume = menu->Volume();
        audio.Volume(volume);
    }
    escapeExits = std::ranges::find(active.controls.keys, VK_ESCAPE) == active.controls.keys.end();
    Fullscreen(active.fullscreen);
    UpdateAspect(active.ultrawide);
    return renderer.SetDlss(menu->Dlss(),menu->GeometryMotion());
}
}
