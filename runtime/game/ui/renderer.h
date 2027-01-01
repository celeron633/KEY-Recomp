// SPDX-License-Identifier: GPL-3.0-only
#pragma once

struct ID3D11DeviceContext;

namespace key::runtime {
class ImGuiRenderer {
public:
    ImGuiRenderer();
    ~ImGuiRenderer();
    ImGuiRenderer(const ImGuiRenderer&) = delete;
    ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;

    void Begin(ID3D11DeviceContext*, unsigned width, unsigned height);
    void End();

private:
    bool initialized{};
};
}
