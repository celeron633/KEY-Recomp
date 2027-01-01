// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "settings.h"
#define NOMINMAX
#include <windows.h>
#include <bitset>
#include <chrono>
#include <optional>

namespace key::runtime {
class Overlay {
public:
    Overlay(GamepadInput&, Settings& active, const Settings& disk, std::filesystem::path file, bool loadError);
    ~Overlay();
    Overlay(const Overlay&) = delete;
    Overlay& operator=(const Overlay&) = delete;
    bool Message(HWND window, UINT msg, WPARAM wp, LPARAM lp);
    void Tick();
    bool Visible() const { return open; }
    int Volume() const { return open ? draft.volume : active.volume; }
    bool Fsr1Enabled() const { return open ? draft.fsr1 : active.fsr1; }
    gx::DlssMode Dlss() const { return open ? draft.dlss : active.dlss; }
    bool GeometryMotion() const { return open ? draft.geometryMotion : active.geometryMotion; }
    void Draw(gx::PresentationInfo info);
    static bool Chord(const PadSample& pad);

private:
    enum Tab { Basic, Graphics, Bindings, Motion, TabCount };
    enum BasicRow { MasterVolume, Language, ShowFps, BasicRows };
    enum GraphicsRow { Fullscreen, Resolution, AntiAliasing, Fsr1, Nvidia, Vectors, Ultrawide, GraphicsRows };
    enum MotionRow {
        Controller,
        Tilt,
        InvertTilt,
        Gain,
        Aim,
        Speed,
        InvertX,
        InvertY,
        GyroZone,
        StickZone,
        Keyboard,
        Calibrate,
        Recenter,
        Defaults,
        MotionRows
    };
    enum class Status { None, Saved, Error, Required, Complete, Canceled, Timeout, NoFont };
    enum class Capture { Idle, Listening, Conflict, Release };
    using Clock = std::chrono::steady_clock;
    GamepadInput& gamepad;
    Settings& active;
    const gx::RenderQuality runningQuality;
    gx::PresentationInfo presentation;
    bool NvidiaActive() const {
        return draft.dlss != gx::DlssMode::Off && presentation.status == gx::DlssStatus::Active;
    }
    Settings saved, draft;
    std::filesystem::path file;
    bool loadError{}, open{}, focused = true, releasing{}, mouseDown{}, altEnter{}, cjk{};
    std::bitset<256> held;
    uint64_t previous{}, blocked{};
    uint32_t device{};
    Capture capture{};
    Clock::time_point deadline{}, last{};
    int conflict{}, tab{}, row{}, column{};
    Status status{};
    bool scroll{};
    MotionState preview, gyroPreview;
    MotionSample sensors;
    PadSample selected;
    std::string controller;
    std::optional<GyroCalibration> calibration;
    int selectNext{};
    bool recenter{};
    float unit = 1;

    const char* T(const char* en, const char* zh) const { return draft.chinese && cjk ? zh : en; }
    int RowCount() const {
        constexpr int counts[]{BasicRows, GraphicsRows, int(Actions.size()) + 2, MotionRows};
        return counts[tab];
    }
    void Open();
    bool Persist(const Settings& data);
    void ToggleFullscreen();
    void Save(bool close);
    void Discard();
    void Page(int index);
    void Navigate(unsigned key);
    void Change(int direction);
    void Reset();
    void Bind(int code);
    void Swap();
    void Clear();
    void Suspend();
    void Preview(const PadSample&, float dt);
    void Layout();
    void Rows();
    void Help();
    void Dialog();
};
}
