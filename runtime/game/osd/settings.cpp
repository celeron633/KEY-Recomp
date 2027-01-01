// SPDX-License-Identifier: GPL-3.0-only
#include "settings.h"
#define NOMINMAX
#include <windows.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace key::runtime {
namespace {
using Json = nlohmann::json;
constexpr std::array ActionNames{"up", "down", "left", "right", "two", "one", "a", "b", "plus", "minus", "home"};
constexpr std::array AxisNames{"left_x-",  "left_x+",  "left_y-",  "left_y+", "right_x-",
                               "right_x+", "right_y-", "right_y+", "lt",      "rt"};
static_assert(ActionNames.size() == Actions.size() &&
              AxisNames.size() == int(PadInputCount) - int(SDL_GAMEPAD_BUTTON_COUNT));

void Require(bool valid, const char* key) {
    if (!valid) throw std::runtime_error(std::string("Invalid OSD setting: ") + key);
}

const char* PadName(int code) {
    if (code < 0) return "none";
    return code < SDL_GAMEPAD_BUTTON_COUNT ? SDL_GetGamepadStringForButton(SDL_GamepadButton(code))
                                           : AxisNames.at(code - SDL_GAMEPAD_BUTTON_COUNT);
}

template <class T> void Number(const Json& section, const char* key, T& value, double low, double high) {
    if (!section.contains(key)) return;
    const auto& field = section.at(key);
    Require(std::is_integral_v<T> ? field.is_number_integer() : field.is_number(), key);
    const auto n = field.get<double>();
    Require(n >= std::min(low, double(T(low))) && n <= std::max(high, double(T(high))), key);
    value = static_cast<T>(n);
}

template <class T, size_t N>
void Source(const Json& section, const char* key, T& value, const std::array<const char*, N>& names) {
    if (!section.contains(key)) return;
    const auto name = section.at(key).get<std::string>();
    const auto it = std::ranges::find(names, name);
    Require(it != names.end(), key);
    value = T(it - names.begin());
}

Json Encode(const Settings& settings) {
    const auto& c = settings.controls;
    const auto& m = settings.motion;
    Json data{{"version", 1},
              {"volume", settings.volume},
              {"language", settings.chinese ? "zh-CN" : "en"},
              {"show_fps", settings.showFps},
              {"fullscreen", settings.fullscreen},
              {"ultrawide", settings.ultrawide},
              {"resolution_scale", settings.quality.scale},
              {"msaa_samples", settings.quality.samples},
              {"fxaa", settings.quality.fxaa},
              {"fsr1", settings.fsr1},
              {"dlss_mode", DlssNames.at(size_t(settings.dlss))},
              {"geometry_motion", settings.geometryMotion},
              {"stick_activation", c.stick},
              {"trigger_activation", c.trigger},
              {"motion",
               {{"tilt", TiltNames.at(size_t(m.tilt))},
                {"pointer", PointerNames.at(size_t(m.pointer))},
                {"tilt_gain", m.tiltGain},
                {"sensitivity", m.sensitivity},
                {"stick_deadzone", m.stickDeadzone},
                {"gyro_deadzone", m.gyroDeadzone},
                {"invert_tilt", m.invertTilt},
                {"invert_x", m.invertX},
                {"invert_y", m.invertY},
                {"keyboard", m.keyboard}}}};
    for (size_t i = 0; i < Actions.size(); ++i) {
        data["keyboard"][ActionNames[i]] = c.keys[i];
        data["gamepad"][ActionNames[i]] = PadName(c.pad[i]);
    }
    const auto& cal = settings.calibration;
    if (!cal.guid.empty()) data["motion"]["calibration"] = {{"guid", cal.guid}, {"bias", cal.bias}};
    return data;
}

Settings Decode(const Json& data) {
    Require(data.is_object() && data.value("version", Json(1)) == 1, "version");
    Settings s;
    Number(data, "volume", s.volume, 0, 100);
    const auto language = data.value("language", "en");
    Require(language == "en" || language == "zh-CN", "language");
    s.chinese = language == "zh-CN";
    s.showFps = data.value("show_fps", false);
    s.fullscreen = data.value("fullscreen", false);
    s.ultrawide = data.value("ultrawide", false);
    Number(data, "resolution_scale", s.quality.scale, 1, 8);
    Number(data, "msaa_samples", s.quality.samples, 1, 4);
    Require(s.quality.Valid(), "resolution_scale or msaa_samples");
    s.quality.fxaa = data.value("fxaa", false);
    s.fsr1 = data.value("fsr1", false);
    Source(data, "dlss_mode", s.dlss, DlssNames);
    s.geometryMotion = data.value("geometry_motion", false);

    auto& c = s.controls;
    Number(data, "stick_activation", c.stick, 5, 95);
    Number(data, "trigger_activation", c.trigger, 5, 95);
    const auto keys = data.value("keyboard", Json::object());
    const auto pad = data.value("gamepad", Json::object());
    Require(keys.is_object() && pad.is_object(), "bindings");
    for (size_t i = 0; i < Actions.size(); ++i) {
        const auto* key = ActionNames[i];
        Number(keys, key, c.keys[i], 0, 254);
        Require(!c.keys[i] || BindableKey(c.keys[i]), key);
        if (pad.contains(key)) {
            const auto name = pad.at(key).get<std::string>();
            int code = -1;
            while (code < PadInputCount && name != PadName(code)) ++code;
            Require(code < PadInputCount, key);
            c.pad[i] = code;
        }
        Require(c.keys[i] || CanClear(c, i, true), key);
    }
    for (size_t i = 0; i < Actions.size(); ++i) {
        Require(!c.keys[i] || std::ranges::count(c.keys, c.keys[i]) == 1, "duplicate key");
        Require(c.pad[i] < 0 || std::ranges::count(c.pad, c.pad[i]) == 1, "duplicate gamepad input");
    }

    const auto motion = data.value("motion", Json::object());
    Require(motion.is_object(), "motion");
    auto& m = s.motion;
    Source(motion, "tilt", m.tilt, TiltNames);
    Source(motion, "pointer", m.pointer, PointerNames);
    Number(motion, "tilt_gain", m.tiltGain, .25, 3);
    Number(motion, "sensitivity", m.sensitivity, .1, 5);
    Number(motion, "stick_deadzone", m.stickDeadzone, 0, .9);
    Number(motion, "gyro_deadzone", m.gyroDeadzone, 0, .1);
    m.invertTilt = motion.value("invert_tilt", false);
    m.invertX = motion.value("invert_x", false);
    m.invertY = motion.value("invert_y", false);
    m.keyboard = motion.value("keyboard", true);
    if (motion.contains("calibration")) {
        const auto& cal = motion.at("calibration");
        auto& guid = s.calibration.guid;
        guid = cal.at("guid").get<std::string>();
        Require(guid.size() == 32 && guid.find_first_not_of("0123456789abcdef") == std::string::npos, "guid");
        const auto& bias = cal.at("bias");
        Require(bias.is_array() && bias.size() == 3, "bias");
        for (int i = 0; i < 3; ++i) {
            Require(bias.at(i).is_number(), "bias");
            const float v = bias.at(i).get<float>();
            Require(std::abs(v) <= .151f, "bias");
            s.calibration.bias[i] = v;
        }
    }
    return s;
}
}

bool BindableKey(unsigned key) {
    return key >= VK_BACK && key < 255 && key != VK_INSERT && key != VK_F10 && key != VK_MENU && key != VK_LWIN &&
           key != VK_RWIN && MapVirtualKeyW(key, MAPVK_VK_TO_VSC) != 0;
}

bool CanClear(const Controls& c, int row, bool keyboard) {
    const auto action = Actions.at(row);
    return action == WiiA || action == WiiB || action == Home || (keyboard ? c.pad[row] >= 0 : c.keys[row] != 0);
}

Settings LoadSettings(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) return {};
    Require(std::filesystem::file_size(path) <= 65536, "file size");
    std::ifstream file(path, std::ios::binary);
    return Decode(Json::parse(file));
}

void SaveSettings(const std::filesystem::path& path, const Settings& settings) {
    auto data = Encode(settings);
    Require(Decode(data) == settings, "round trip");
    if (!path.parent_path().empty()) std::filesystem::create_directories(path.parent_path());
    auto temp = path;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    try {
        std::ofstream file;
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file.open(temp, std::ios::binary | std::ios::trunc);
        file << data.dump(2) << '\n';
        file.close();
        if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::system_error(GetLastError(), std::system_category(), "Replace OSD settings");
    } catch (...) {
        DeleteFileW(temp.c_str());
        throw;
    }
}
}
