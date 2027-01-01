// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "../input/gamepad.h"
#include "gx/d3d11_renderer.h"
#include <filesystem>

namespace key::runtime {
inline constexpr std::array TiltNames{"auto",          "sensor",    "triggers", "right_stick_y",
                                      "right_stick_x", "shoulders", "keyboard", "disabled"};
inline constexpr std::array PointerNames{"auto", "mouse", "gyro", "right_stick", "disabled"};
inline constexpr std::array DlssNames{"off", "quality", "balanced", "performance", "dlaa"};
static_assert(DlssNames.size() == size_t(gx::DlssMode::Dlaa)+1);

struct Settings {
    int volume = 100;
    bool chinese{}, showFps{}, fullscreen{}, fsr1{}, ultrawide{};
    gx::RenderQuality quality;
    gx::DlssMode dlss{};
    bool geometryMotion{};
    Controls controls;
    MotionSettings motion;
    Calibration calibration;
    bool operator==(const Settings&) const = default;
};

bool BindableKey(unsigned key);
bool CanClear(const Controls& controls, int row, bool keyboard);
Settings LoadSettings(const std::filesystem::path& path);
void SaveSettings(const std::filesystem::path& path, const Settings& settings);
}
