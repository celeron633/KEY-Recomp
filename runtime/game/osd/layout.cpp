// SPDX-License-Identifier: GPL-3.0-only
// Layout, palette and interaction model adapted from kirby-epic-yarn-recomp.
#include "overlay.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <format>

namespace key::runtime {
namespace {
constexpr ImU32 Ink = IM_COL32(231, 235, 245, 255), Muted = IM_COL32(165, 178, 202, 255);
constexpr ImU32 Accent = IM_COL32(137, 177, 255, 255), Cell = IM_COL32(32, 39, 54, 245);
constexpr ImU32 Selected = IM_COL32(46, 61, 91, 255), Edge = IM_COL32(67, 80, 105, 255);
constexpr ImU32 Warning = IM_COL32(255, 169, 148, 255);
struct Label {
    const char* en;
    const char* zh;
};
constexpr Label Tabs[]{{"Basic", "基本"}, {"Graphics", "图形"}, {"Controls", "按键"}, {"Motion", "体感"}};
constexpr Label BasicText[]{{"Master volume", "主音量"}, {"OSD Language", "菜单语言"}, {"Show FPS", "显示帧率"}};
constexpr Label GraphicsText[]{{"Fullscreen", "全屏"}, {"Internal resolution", "内部分辨率"},
                               {"Anti-aliasing", "抗锯齿"}, {"AMD FSR 1", "AMD FSR 1"},
                               {"NVIDIA DLSS", "NVIDIA DLSS"}, {"Geometry motion", "几何运动矢量"},
                               {"Ultrawide (21:9)", "超宽屏 (21:9)"}};
constexpr Label NvidiaModes[]{{"Off", "关闭"}, {"Quality", "质量"}, {"Balanced", "平衡"},
                              {"Performance", "性能"}, {"DLAA", "DLAA"}};
static_assert(std::size(NvidiaModes) == DlssNames.size());
constexpr Label ActionsText[]{{"Move up", "向上"},
                              {"Move down", "向下"},
                              {"Move left", "向左"},
                              {"Move right", "向右"},
                              {"Jump / Confirm", "跳跃 / 确认"},
                              {"Yarn / Cancel", "毛线 / 取消"},
                              {"Wii A", "Wii A"},
                              {"Wii B", "Wii B"},
                              {"Pause / Plus", "暂停 / 加号"},
                              {"Map / Minus", "地图 / 减号"},
                              {"HOME", "HOME"}};
constexpr Label MotionText[]{{"Preview controller", "预览手柄"},   {"Tilt source", "倾斜来源"},
                             {"Reverse tilt", "反转倾斜"},         {"Tilt sensitivity", "倾斜灵敏度"},
                             {"Pointer source", "指针来源"},       {"Pointer sensitivity", "指针灵敏度"},
                             {"Invert pointer X", "反转指针横轴"}, {"Invert pointer Y", "反转指针纵轴"},
                             {"Gyro deadzone", "陀螺仪死区"},      {"Right stick deadzone", "右摇杆死区"},
                             {"Keyboard motion", "键盘体感辅助"},  {"Calibrate gyro", "校准陀螺仪"},
                             {"Recenter preview", "预览回中"},     {"Reset motion settings", "重置体感设置"}};
constexpr Label Tilts[]{{"Auto", "自动"},
                        {"Accelerometer", "加速度计"},
                        {"Triggers (LT/RT)", "扳机 (LT/RT)"},
                        {"Right stick Y", "右摇杆纵轴"},
                        {"Right stick X", "右摇杆横轴"},
                        {"Bumpers (LB/RB)", "肩键 (LB/RB)"},
                        {"Keyboard", "键盘"},
                        {"Disabled", "禁用"}};
constexpr Label Pointers[]{
    {"Auto", "自动"}, {"Mouse", "鼠标"}, {"Gyroscope", "陀螺仪"}, {"Right stick", "右摇杆"}, {"Disabled", "禁用"}};
static_assert(std::size(ActionsText) == Actions.size() && std::size(Tilts) == TiltNames.size() &&
              std::size(Pointers) == PointerNames.size());

std::string KeyName(unsigned key) {
    if (!key) return "-";
    if (key == VK_CONTROL) return "Ctrl";
    if (key == VK_ESCAPE) return "Esc";
    if (key == VK_RETURN) return "Enter";
    if (key == VK_SPACE) return "Space";
    if (key >= VK_LEFT && key <= VK_DOWN) {
        constexpr const char* arrows[]{"Left", "Up", "Right", "Down"};
        return arrows[key - VK_LEFT];
    }
    wchar_t text[64]{};
    const int length = GetKeyNameTextW(MapVirtualKeyW(key, MAPVK_VK_TO_VSC) << 16, text, 64);
    char utf8[256]{};
    if (length && WideCharToMultiByte(CP_UTF8, 0, text, length, utf8, 255, nullptr, nullptr)) return utf8;
    return std::format("VK {}", key);
}

const char* PadName(int code) {
    constexpr const char* names[]{"A / South", "B / East", "X / West",   "Y / North",  "Back",
                                  "Guide",     "Start",    "L3",         "R3",         "LB",
                                  "RB",        "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right"};
    constexpr const char* axes[]{"LS Left",  "LS Right", "LS Up",   "LS Down", "RS Left",
                                 "RS Right", "RS Up",    "RS Down", "LT",      "RT"};
    if (code < 0) return "-";
    if (code < std::size(names)) return names[code];
    if (code < SDL_GAMEPAD_BUTTON_COUNT) return SDL_GetGamepadStringForButton(SDL_GamepadButton(code));
    return axes[code - SDL_GAMEPAD_BUTTON_COUNT];
}

void TextBox(ImVec2 pos, ImVec2 size, const char* label, ImU32 color, float font, bool center = false) {
    auto* draw = ImGui::GetWindowDrawList();
    const auto width = ImGui::GetFont()->CalcTextSizeA(font, 10000, 0, label).x;
    const auto fit = std::clamp((size.x - 8) / std::max(width, 1.f), .65f, 1.f);
    draw->PushClipRect(pos, {pos.x + size.x, pos.y + size.y}, true);
    if (center) pos.x += std::max(0.f, (size.x - width * fit) / 2);
    pos.y += (size.y - font * fit) / 2;
    draw->AddText(ImGui::GetFont(), font * fit, pos, color, label);
    draw->PopClipRect();
}

bool Button(const char* id, const char* label, ImVec2 pos, ImVec2 size, bool active = false) {
    ImGui::SetCursorScreenPos(pos);
    const bool pressed = ImGui::InvisibleButton(id, size);
    const bool hover = ImGui::IsItemHovered();
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 end{pos.x + size.x, pos.y + size.y};
    draw->AddRectFilled(pos, end, hover ? IM_COL32(55, 70, 96, 255) : active ? Selected : Cell, 6);
    draw->AddRect(pos, end, active ? Accent : Edge, 6);
    TextBox(pos, size, label, active ? Accent : Ink, ImGui::GetFontSize(), true);
    return pressed;
}
}

void Overlay::Layout() {
    const auto size = ImGui::GetIO().DisplaySize;
    unit = std::clamp(std::min(size.x / 960, size.y / 540), .45f, 3.f);
    const float u = unit, pad = 26 * u, top = 88 * u, foot = size.y - 90 * u;
    const float split = size.x * .61f;
    const float height = std::max(40 * u, foot - top - 12 * u);
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {6 * u, 6 * u});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5 * u);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(9, 12, 19, 232));
    ImGui::PushStyleColor(ImGuiCol_Text, Ink);
    ImGui::PushStyleColor(ImGuiCol_SliderGrab, Accent);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, Cell);
    ImGui::Begin("Settings", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PushFont(nullptr, 18 * u);
    ImGui::BeginDisabled(capture != Capture::Idle);
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled({0, 0}, {size.x, 69 * u}, IM_COL32(25, 30, 42, 255));
    TextBox({pad, 0}, {size.x - 554 * u, 69 * u}, "Kirby's Epic Yarn", Ink, 25 * u);
    for (int i = 0; i < TabCount; ++i) {
        ImGui::PushID(i);
        if (Button("tab", T(Tabs[i].en, Tabs[i].zh), {size.x - pad - (TabCount - i) * 122 * u, 13 * u},
                   {114 * u, 42 * u}, tab == i) &&
            tab != i)
            Page(i);
        ImGui::PopID();
    }
    const auto heading = tab == Basic      ? T("BASIC SETTINGS", "基本设置")
                         : tab == Graphics ? T("DISPLAY", "显示设置")
                         : tab == Bindings ? T("BUTTON BINDINGS", "按键绑定")
                                           : T("MOTION CONTROLS", "体感控制");
    TextBox({pad, top}, {split - pad, 24 * u}, heading, Accent, 16 * u);
    if (tab == Bindings) {
        const float width = split - 2 * pad - ImGui::GetStyle().ScrollbarSize;
        TextBox({pad + .37f * width, top}, {.315f * width, 24 * u}, T("Gamepad", "手柄"), Muted, 16 * u, true);
        TextBox({pad + .685f * width, top}, {.315f * width, 24 * u}, T("Keyboard", "键盘"), Muted, 16 * u, true);
    }
    ImGui::SetCursorScreenPos({pad, top + 32 * u});
    ImGui::PushID(tab);
    ImGui::BeginChild("rows", {split - 2 * pad, height - 32 * u});
    Rows();
    ImGui::EndChild();
    ImGui::PopID();

    ImGui::SetCursorScreenPos({split, top});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, IM_COL32(22, 27, 38, 247));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {18 * u, 16 * u});
    ImGui::BeginChild("help", {size.x - split - pad, height},
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PushFont(nullptr, 16 * u);
    Help();
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    draw->AddLine({pad, foot}, {size.x - pad, foot}, Edge);
    const auto message = [&] {
        if (loadError)
            return T("Invalid settings file. Fix it and restart to enable saving.",
                     "配置文件无效，请修复后重启再保存。");
        if (calibration)
            return T("Hold still for two seconds. Esc cancels calibration.", "请静置手柄两秒，按 Esc 取消校准。");
        if (status == Status::None || status == Status::Saved) {
            if (draft.quality != active.quality)
                return T("Save and restart the game to apply graphics quality changes.",
                         "保存并重启游戏后，新的画质设置生效。");
            if (draft == active && active.quality != runningQuality)
                return T("Settings saved. Restart the game to apply graphics quality changes.",
                         "设置已保存。重启游戏后，新的画质设置生效。");
        }
        switch (status) {
        case Status::Saved: return T("Settings saved.", "设置已保存。");
        case Status::Error:
            return T("Save failed. Check file access or external changes.", "保存失败，请检查文件权限或外部更改。");
        case Status::Required: return T("Keep at least one binding for this action.", "该操作至少要保留一个按键。");
        case Status::Complete: return T("Calibration complete. Save to keep it.", "校准完成，保存后生效。");
        case Status::Canceled: return T("Calibration canceled.", "已取消校准。");
        case Status::Timeout: return T("Binding timed out.", "绑定超时。");
        case Status::NoFont: return "Install Microsoft YaHei or SimSun to use Chinese.";
        default:
            return draft == active
                       ? T("Game continues behind this menu.", "菜单打开时游戏仍在运行。")
                       : T("Unsaved changes. Close to save and apply.", "有未保存的更改，关闭菜单将保存并应用。");
        }
    }();
    TextBox({pad, foot + 3 * u}, {size.x - 2 * pad, 30 * u}, message,
            loadError || status == Status::Error || status == Status::Required ? Warning
            : draft == active                                                  ? Muted
                                                                               : Accent,
            16 * u);
    const auto y = foot + 37 * u;
    if (Button("save", T("Save  [S]", "保存  [S]"), {pad, y}, {118 * u, 38 * u})) Save(false);
    if (Button("discard", T("Discard  [D]", "放弃更改  [D]"), {pad + 130 * u, y}, {118 * u, 38 * u})) Discard();
    TextBox(
        {pad + 260 * u, y}, {size.x - 2 * pad - 415 * u, 38 * u},
        T("Q / E   Tabs      Arrows   Select      Enter   Confirm", "Q / E  切换页面     方向键  选择     Enter  确认"),
        Muted, 16 * u, true);
    if (Button("close", T("Close  [Esc]", "关闭  [Esc]"), {size.x - pad - 140 * u, y}, {140 * u, 38 * u}))
        Navigate(VK_ESCAPE);
    ImGui::EndDisabled();
    if (capture != Capture::Idle) Dialog();
    ImGui::PopFont();
    ImGui::End();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(4);
}

void Overlay::Rows() {
    static_assert(std::size(BasicText) == BasicRows);
    static_assert(std::size(MotionText) == MotionRows);
    static_assert(std::size(GraphicsText) == GraphicsRows);
    const auto label = [&](Label l) { return T(l.en, l.zh); };
    const auto on = [&](bool b) { return b ? T("On", "开启") : T("Off", "关闭"); };
    const auto graphicsValue = [&](int i) -> std::string {
        const auto& q = draft.quality;
        if (i == Fullscreen) return on(draft.fullscreen);
        if (i == Ultrawide) return on(draft.ultrawide);
        if (i == Fsr1) return NvidiaActive() ? T("Suspended", "暂停使用") : on(draft.fsr1);
        if (i == Nvidia) return label(NvidiaModes[int(draft.dlss)]);
        if (i == Vectors) return draft.dlss == gx::DlssMode::Off ? T("Requires DLSS or DLAA", "需开启 DLSS 或 DLAA")
                                                               : on(draft.geometryMotion);
        if (i == Resolution) return std::format("{}x  ({} x {})", q.scale, 640 * q.scale, 480 * q.scale);
        if (NvidiaActive()) return q.samples == 4 ? "4x MSAA" : on(false);
        if (q.samples == 4) return q.fxaa ? "4x MSAA + FXAA" : "4x MSAA";
        return q.fxaa ? "FXAA" : on(false);
    };
    const auto& m = draft.motion;
    const auto motionValue = [&](int i) -> std::string {
        switch (i) {
        case Controller: return controller.empty() ? T("No controller", "未连接手柄") : controller;
        case Tilt: return label(Tilts[int(m.tilt)]);
        case InvertTilt: return on(m.invertTilt);
        case Gain: return std::format("{:.2f}", m.tiltGain);
        case Aim: return label(Pointers[int(m.pointer)]);
        case Speed: return std::format("{:.1f}", m.sensitivity);
        case InvertX: return on(m.invertX);
        case InvertY: return on(m.invertY);
        case GyroZone: return std::format("{:.3f} rad/s", m.gyroDeadzone);
        case StickZone: return std::format("{:.0f}%", m.stickDeadzone * 100);
        case Keyboard: return on(m.keyboard);
        case Calibrate:
            return calibration                                   ? T("Cancel calibration", "取消校准")
                   : selected.state.gyro && selected.state.accel ? T("Hold still for 2s", "静置两秒")
                                                                 : T("Sensors unavailable", "传感器不可用");
        case Recenter: return T("Recenter", "回中");
        default: return T("Restore defaults", "恢复默认");
        }
    };
    const float u = unit;
    const auto width = ImGui::GetContentRegionAvail().x;
    for (int i = 0; i < RowCount(); ++i) {
        const bool binding = tab == Bindings && i < Actions.size();
        const bool volume = tab == Basic && i == MasterVolume;
        const bool slider = volume || (tab == Bindings && !binding);
        const bool action = tab == Motion && i >= Calibrate;
        const bool locked = tab == Graphics && ((i == Fsr1 && NvidiaActive()) ||
            (i == Vectors && draft.dlss == gx::DlssMode::Off) ||
            ((i == Nvidia || i == Vectors) && presentation.status == gx::DlssStatus::MotionDebug));
        const auto title = tab == Basic          ? label(BasicText[i])
                           : tab == Graphics     ? label(GraphicsText[i])
                           : tab == Motion       ? label(MotionText[i])
                           : binding             ? label(ActionsText[i])
                           : i == Actions.size() ? T("Stick activation", "摇杆触发阈值")
                                                 : T("Trigger activation", "扳机触发阈值");
        ImGui::PushID(i);
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float h = (tab == Graphics ? 45 : 48) * u, name = width * (binding ? .37f : .46f);
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(pos, {pos.x + width, pos.y + h}, row == i ? Selected : Cell, 6 * u);
        if (row == i) draw->AddRectFilled(pos, {pos.x + 4 * u, pos.y + h}, Accent, 3 * u);
        if (ImGui::InvisibleButton("label", {name, h})) row = i;
        TextBox({pos.x + 14 * u, pos.y}, {name - 15 * u, h}, title, Ink, 17 * u);
        if (slider) {
            auto& c = draft.controls;
            int& value = volume ? draft.volume : i == Actions.size() ? c.stick : c.trigger;
            ImGui::SetCursorScreenPos({pos.x + name, pos.y + (h - ImGui::GetFrameHeight()) / 2});
            ImGui::SetNextItemWidth(width - name - 10 * u);
            if (ImGui::SliderInt("##percent", &value, volume ? 0 : 5, volume ? 100 : 95, "%d%%",
                                 ImGuiSliderFlags_NoInput))
                status = Status::None;
            if (ImGui::IsItemActive()) row = i;
        } else {
            const int n = binding ? 2 : 1;
            const float cell = (width - name) / n;
            for (int j = 0; j < n; ++j) {
                const ImVec2 at{pos.x + name + j * cell, pos.y + 6 * u};
                std::string value = binding ? (j ? KeyName(draft.controls.keys[i]) : PadName(draft.controls.pad[i]))
                                    : tab == Basic && i == ShowFps ? on(draft.showFps)
                                    : tab == Basic    ? (draft.chinese && cjk ? "简体中文" : "English")
                                    : tab == Graphics ? graphicsValue(i)
                                                      : motionValue(i);
                if (locked) {
                    TextBox(at, {cell - 7*u,h - 12*u}, value.c_str(), Muted, 17*u, true);
                    continue;
                }
                if (!binding && !action) value = "<   " + value + "   >";
                if (Button(j ? "key" : "value", value.c_str(), at, {cell - 7 * u, h - 12 * u},
                           row == i && (!binding || column == j))) {
                    row = i;
                    column = j;
                    Change(binding || action ? 0 : ImGui::GetIO().MousePos.x < at.x + cell * .5f ? -1 : 1);
                }
            }
        }
        if (scroll && row == i) {
            ImGui::SetScrollHereY(.5f);
            scroll = false;
        }
        ImGui::SetCursorScreenPos({pos.x, pos.y + h});
        ImGui::Dummy({1, 0});
        ImGui::PopID();
    }
}

void Overlay::Help() {
    const auto text = [](const char* value) { ImGui::TextWrapped("%s", value); };
    const auto heading = [](const char* value) {
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Accent), "%s", value);
        ImGui::Spacing();
    };
    if (tab == Motion) {
        constexpr Label hints[]{
            {"Choose a controller to preview. The game still uses the first controller.",
             "切换要预览的手柄，游戏仍使用第一只手柄。"},
            {"Auto tries gravity, triggers, stick and bumpers. Test LB/RB on this row.",
             "自动依次尝试重力、扳机、摇杆和肩键。选中此行可测试肩键。"},
            {"Swap the direction of tilt.", "反转手柄倾斜方向。"},
            {"Adjust the tilt angle from 0.25 to 3 times the input.", "将手柄倾角调整为输入的 0.25 至 3 倍。"},
            {"Auto prefers gyro, then a free right stick with trigger tilt, then mouse.",
             "自动优先使用陀螺仪，扳机倾斜时可用空闲右摇杆，最后使用鼠标。"},
            {"Set gyro and right stick speed. Mouse speed stays the same.",
             "调整陀螺仪和右摇杆速度，鼠标速度保持不变。"},
            {"Reverse horizontal aiming.", "反转手柄指针的水平方向。"},
            {"Reverse vertical aiming.", "反转手柄指针的垂直方向。"},
            {"Ignore slow rotations to reduce drift. Calibrate first.", "忽略缓慢转动以减少漂移，建议先校准。"},
            {"Ignore small right stick movements for tilt and aiming.", "倾斜和瞄准时忽略右摇杆的轻微偏移。"},
            {"Q/E tilt, R recenters and C calibrates in game. Disable to free these keys.",
             "游戏内 Q/E 倾斜，R 回中，C 临时校准。关闭可避免与改键冲突。"},
            {"Keep the controller still for two seconds. Movement restarts calibration.",
             "请静置手柄两秒，移动会重新计时。校准值按手柄型号保存。"},
            {"Center the preview dot. Click the right stick to recenter in game.",
             "将预览光点移回中心。游戏内按下右摇杆回中。"},
            {"Reset motion and clear saved calibration.", "恢复体感默认值并清除已保存的校准。"}};
        static_assert(std::size(hints) == MotionRows);
        heading(T("LIVE PREVIEW", "实时预览"));
        const auto available = [&](bool ok) { return ok ? T("Ready", "可用") : T("N/A", "不可用"); };
        ImGui::Text("%s  %s     %s  %s", T("Gyro", "陀螺仪"), available(bool(selected.state.gyro)),
                    T("Accel", "加速度计"), available(bool(selected.state.accel)));
        const auto tilt = Tilts[int(preview.Tilt())], aim = Pointers[int(preview.Aim())];
        const auto angle = std::atan2(-sensors.gravity[1], sensors.gravity[2]);
        const bool unavailable = preview.Tilt() == TiltSource::Disabled && draft.motion.tilt != TiltSource::Disabled;
        ImGui::Text("%s  %s   %+.1f°", T("Tilt", "倾斜"), unavailable ? T("N/A", "不可用") : T(tilt.en, tilt.zh),
                    angle * 57.29578f);
        ImGui::Text("%s  %s", T("Pointer", "指针"), T(aim.en, aim.zh));
        const auto pos = ImGui::GetCursorScreenPos();
        const float w = ImGui::GetContentRegionAvail().x, h = 102 * unit, x = pos.x + w / 2, y = pos.y + h / 2;
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(pos, {pos.x + w, pos.y + h}, IM_COL32(13, 19, 29, 255), 6);
        draw->AddLine({pos.x, y}, {pos.x + w, y}, Edge);
        draw->AddLine({x, pos.y}, {x, pos.y + h}, Edge);
        if (preview.Tilt() != TiltSource::Disabled) {
            const float dx = std::cos(angle) * h * .4f, dy = std::sin(angle) * h * .4f;
            draw->AddLine({x - dx, y - dy}, {x + dx, y + dy}, IM_COL32(133, 219, 170, 255), 3 * unit);
        }
        if (const auto p = sensors.pointer)
            draw->AddCircleFilled({x + p->x * (w / 2 - 7 * unit), y + p->y * (h / 2 - 7 * unit)}, 5 * unit,
                                  IM_COL32(246, 166, 205, 255));
        if (!selected.state.id) TextBox(pos, {w, h}, T("No controller", "未连接手柄"), Muted, 16 * unit, true);
        ImGui::Dummy({w, h});
        if (calibration) ImGui::ProgressBar(std::min(calibration->Seconds() / 2, 1.f), {-1, 16 * unit});
        heading(T(MotionText[row].en, MotionText[row].zh));
        text(T(hints[row].en, hints[row].zh));
        return;
    }
    if (tab == Bindings) {
        heading(T("BUTTON BINDINGS", "按键绑定"));
        text(T("Choose a gamepad or keyboard slot. Press Enter or the south button to bind a new input.",
               "选择手柄或键盘栏，按 Enter 或手柄下方面键录入新按键。"));
        text(T("Use a button, stick direction or trigger. Center sticks before binding.",
               "支持按键、摇杆方向和扳机。录入前请让摇杆回中。"));
        ImGui::Spacing();
        text(T("R or the west button restores defaults. S or the north button saves.",
               "R 或手柄左方面键恢复默认，S 或上方面键保存。"));
        ImGui::Spacing();
        if (row < Actions.size() && ImGui::Button(T("Clear binding  [Del]", "清除绑定  [Del]"))) Clear();
        if (ImGui::Button(T("Reset controls  [R]", "重置按键  [R]"))) Reset();
        return;
    }
    if (tab == Graphics) {
        const auto& info = presentation;
        using S = gx::DlssStatus;
        const bool live = info.status == S::Active;
        const bool fallback = info.status == S::Unavailable || info.status == S::Failed || info.status == S::Paused;
        const auto mode = NvidiaModes[int(info.mode)];
        const std::string title = live ? (info.mode == gx::DlssMode::Dlaa ? "DLAA" :
                                          std::format("DLSS  {}", T(mode.en,mode.zh)))
            : info.status == S::MotionDebug ? T("Motion debug", "运动调试")
            : info.fsr1 ? "AMD FSR 1" : T("Standard", "常规显示");
        const auto pos = ImGui::GetCursorScreenPos();
        const float u = unit, w = ImGui::GetContentRegionAvail().x;
        const auto tint = fallback ? Warning : live ? IM_COL32(132,223,186,255) : Accent;
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(pos,{pos.x+w,pos.y+100*u}, Cell, 8*u);
        draw->AddCircleFilled({pos.x+13*u,pos.y+17*u},3.5f*u,tint);
        TextBox({pos.x+23*u,pos.y+3*u},{w*.43f,28*u},T("LIVE OUTPUT","当前输出"),tint,14*u);
        TextBox({pos.x+w*.47f,pos.y+3*u},{w*.53f,28*u},title.c_str(),Ink,16*u,true);
        draw->AddLine({pos.x+10*u,pos.y+33*u},{pos.x+w-10*u,pos.y+33*u},Edge);
        const auto size = [&](float x, const char* name, unsigned width, unsigned height) {
            TextBox({x,pos.y+36*u},{w*.46f,22*u},name,Muted,14*u,true);
            const auto value = std::format("{} x {}",width,height);
            TextBox({x,pos.y+56*u},{w*.46f,35*u},value.c_str(),Ink,19*u,true);
        };
        size(pos.x,T("Input","输入"),info.inputWidth,info.inputHeight);
        size(pos.x+w*.54f,T("Output","输出"),info.outputWidth,info.outputHeight);
        const float x = pos.x+w*.5f, y = pos.y+74*u;
        draw->AddLine({x-9*u,y},{x+5*u,y},tint,2*u);
        draw->AddTriangleFilled({x+9*u,y},{x+2*u,y-5*u},{x+2*u,y+5*u},tint);
        ImGui::Dummy({w,100*u});
        if (fallback) {
            ImGui::PushStyleColor(ImGuiCol_Text, Warning);
            if (info.status == S::Paused)
                text(T("NVIDIA paused. Use a window of at least 640 x 360.", "NVIDIA 已暂停。请将窗口调至至少 640 x 360。"));
            else if (info.status == S::Unavailable)
                text(T("NVIDIA unavailable. Check the GPU, driver and Streamline files.",
                       "NVIDIA 不可用，已回退。请检查显卡、驱动和 Streamline 文件。"));
            else text(T("NVIDIA processing failed. See the log for details.", "NVIDIA 处理失败，已回退。详情见日志。"));
            ImGui::PopStyleColor();
        } else if (live) {
            text(info.geometry ? T("Geometry + image matching", "几何运动矢量与图像匹配")
                               : T("Image matching only", "仅使用图像匹配"));
        }
        ImGui::Spacing();
        heading(T(GraphicsText[row].en,GraphicsText[row].zh));
        if (row == Fullscreen)
            text(T("Save to apply borderless fullscreen, or press Alt+Enter to switch and save it now.",
                   "保存后切换无边框全屏。按 Alt+Enter 可立即切换并只保存全屏设置。"));
        else if (row == Ultrawide)
            text(T("Save to widen the window to 21:9. In fullscreen, the view follows the monitor. Some stages may have gaps at the edges.",
                   "保存后窗口调整为 21:9，全屏时视野跟随显示器比例。部分关卡边缘可能缺少背景。"));
        else if ((row == Nvidia || row == Vectors) && info.status == S::MotionDebug)
            text(T("Restart without --motion-debug to use NVIDIA modes.", "去掉 --motion-debug 并重启后可使用 NVIDIA 模式。"));
        else if (row == Nvidia)
            text(T("Quality, Balanced and Performance progressively reduce input resolution. DLAA uses output resolution. Preview changes live.",
                   "质量、平衡、性能逐档降低输入分辨率。DLAA 使用输出分辨率。切换后即时预览。"));
        else if (row == Vectors)
            text(T("With DLSS or DLAA, use motion from tracked objects. Other pixels use image matching. This uses more GPU memory.",
                   "开启 DLSS 或 DLAA 后可使用跟踪对象的运动矢量，其余像素用图像匹配。会增加显存开销。"));
        else if ((row == Fsr1 || row == AntiAliasing) && live)
            text(T("DLSS and DLAA suspend FSR 1 and FXAA. Turn NVIDIA off to restore them. MSAA changes require a restart.",
                   "DLSS 和 DLAA 会暂停 FSR 1 与 FXAA，关闭 NVIDIA 后自动恢复。调整 MSAA 需要重启。"));
        else if (row == Fsr1)
            text(T("Preview AMD FSR 1 upscaling and sharpening. At equal or smaller output sizes, only sharpening is applied.",
                   "实时预览 AMD FSR 1 放大和锐化效果。等大或缩小显示时仅使用 FSR 锐化。"));
        else if (row == Resolution)
            text(T("Render at 1x to 6x or 8x. Higher values sharpen detail and use more GPU memory. Window size stays the same.",
                   "可选 1 至 6 倍或 8 倍。倍率越高，细节越清晰，显存占用越大。窗口大小保持不变。"));
        else
            text(T("FXAA smooths the final image and may soften fine detail. 4x MSAA smooths polygon edges and uses more GPU memory. You can combine both.",
                   "FXAA 平滑最终画面，细节可能变柔和。4x MSAA 平滑多边形边缘，显存占用更高。两者可同时开启。"));
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        text(T("Esc saves and closes. D discards the preview.", "Esc 保存并关闭，D 放弃预览。"));
        return;
    }
    heading(T("SETTINGS", "设置说明"));
    if (row == MasterVolume)
        text(T("Adjust master volume from 0 to 100%. Use left and right for 1% steps. Set to 0% to mute.",
               "左右键每次调整 1% 音量，也可拖动滑块。设为 0% 时静音。"));
    else if (row == Language)
        text(T("Choose English or Simplified Chinese for this menu. Game text stays unchanged.",
               "选择英语或简体中文。此选项只影响菜单，游戏文本保持不变。"));
    else
        text(T("Show the output frame rate in the top right during gameplay.",
               "在游戏画面右上角显示输出帧率。"));
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    text(T("Insert / F10 or Back + Start opens this menu. Use Q / E or LB / RB to switch tabs.",
           "Insert / F10 或手柄 Back + Start 打开菜单。Q / E 或 LB / RB 切换页面。"));
    text(T("Esc saves and closes. Discard cancels unsaved edits.",
           "Esc 保存并关闭，放弃更改可撤销未保存的修改。"));
}

void Overlay::Dialog() {
    const auto size = ImGui::GetIO().DisplaySize;
    const float u = unit;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 165));
    ImGui::Begin("Capture", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    const float x = size.x / 2 - 280 * u, y = size.y / 2 - 108 * u;
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled({x, y}, {x + 560 * u, y + 216 * u}, IM_COL32(26, 33, 48, 255), 10 * u);
    draw->AddRect({x, y}, {x + 560 * u, y + 216 * u}, Accent, 10 * u);
    const bool swap = capture == Capture::Conflict;
    const auto title = swap     ? T("Binding already in use", "按键已被占用")
                       : column ? T("Assign a key", "绑定键盘按键")
                                : T("Assign a gamepad input", "绑定手柄输入");
    TextBox({x + 24 * u, y + 19 * u}, {512 * u, 36 * u}, title, Accent, 23 * u);
    const auto other = ActionsText[conflict];
    const std::string description = swap ? std::string(T("Swap with  ", "交换按键  ")) + T(other.en, other.zh)
                                    : capture == Capture::Release
                                        ? T("Release the input to continue.", "松开按键以继续。")
                                        : T("Press a new input within 15 seconds.", "请在 15 秒内按下新按键。");
    TextBox({x + 24 * u, y + 70 * u}, {512 * u, 42 * u}, description.c_str(), Ink, 18 * u);
    const ImVec2 left{x + 24 * u, y + 150 * u}, button{210 * u, 42 * u};
    if (swap) {
        if (Button("swap", T("Swap  [Enter]", "交换  [Enter]"), left, button, true)) Swap();
    } else if (column && capture == Capture::Listening && Button("escape", T("Use Escape", "使用 Esc"), left, button))
        Bind(VK_ESCAPE);
    if (Button("cancel", T("Cancel  [Esc]", "取消  [Esc]"), {x + 326 * u, left.y}, button)) capture = Capture::Idle;
    ImGui::End();
    ImGui::PopStyleColor();
}
}
