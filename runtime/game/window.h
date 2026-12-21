// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "audio_output.h"
#include "osd/overlay.h"

namespace key::runtime {
struct Window {
    HWND hwnd{};
    std::optional<Overlay> menu;
    bool escapeExits = true;

    ~Window();
    void Open(GamepadInput&, Settings&, const Settings&, const std::filesystem::path&, bool loadError);
    bool Pump();
    void Frame(gx::D3D11Renderer&, AudioOutput&, const Settings&);

private:
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    bool fullscreen{}, visible{};
    int volume{};
    void Fullscreen(bool enable);
};
}
