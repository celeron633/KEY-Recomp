// SPDX-License-Identifier: GPL-3.0-only
#include "renderer.h"
#include <imgui.h>
#include <backends/imgui_impl_dx11.h>
#include <d3d11.h>
#include <stdexcept>

namespace key::runtime {
ImGuiRenderer::ImGuiRenderer() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = io.LogFilename = nullptr;
}

ImGuiRenderer::~ImGuiRenderer() {
    if (initialized) ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext();
}

void ImGuiRenderer::Begin(ID3D11DeviceContext* context, unsigned w, unsigned h) {
    if (!initialized) {
        ID3D11Device* device = nullptr;
        context->GetDevice(&device);
        initialized = ImGui_ImplDX11_Init(device, context);
        device->Release();
        if (!initialized) throw std::runtime_error("Cannot initialize ImGui renderer");
    }
    auto& io = ImGui::GetIO();
    io.DisplaySize = {float(w), float(h)};
    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();
}

void ImGuiRenderer::End() {
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}
}
