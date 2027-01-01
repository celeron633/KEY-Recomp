// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "audio_output.h"
#include "hud/fps.h"
#include "osd/overlay.h"
#include "ui/renderer.h"

namespace key::runtime {
struct Window {
    HWND hwnd{};
    std::optional<ImGuiRenderer> ui;
    std::optional<Overlay> menu;
    bool escapeExits = true;
    float horizontalScale = 1;

    ~Window();
    void Open(GamepadInput&, Settings&, const Settings&, const std::filesystem::path&, bool loadError);
    bool Pump();
    bool Frame(gx::D3D11Renderer&, AudioOutput&, const Settings&);

private:
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    bool fullscreen{}, overlayEnabled{}, wideWindow{};
    FpsCounter fps;
    int volume{};
    void Fullscreen(bool enable);
    void UpdateAspect(bool ultrawide);
};
}
