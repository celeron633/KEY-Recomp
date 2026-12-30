// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "audio_output.h"
#include "osd/overlay.h"

namespace key::runtime {
struct Window {
    HWND hwnd{};
    std::optional<Overlay> menu;
    bool escapeExits = true;
    float horizontalScale = 1;

    ~Window();
    void Open(GamepadInput&, Settings&, const Settings&, const std::filesystem::path&, bool loadError);
    bool Pump();
    bool Frame(gx::D3D11Renderer&, AudioOutput&, const Settings&);

private:
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    bool fullscreen{}, visible{}, wideWindow{};
    int volume{};
    void Fullscreen(bool enable);
    void UpdateAspect(bool ultrawide);
};
}
