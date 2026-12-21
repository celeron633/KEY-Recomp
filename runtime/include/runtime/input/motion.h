// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <array>
#include <cstdint>
#include <optional>

namespace key::runtime {
// Physical Remote bits for a sideways grip, D-pad on the left.
enum RemoteButton : uint16_t {
    MoveDown = 1, MoveUp = 2, MoveRight = 4, MoveLeft = 8, Plus = 0x10,
    Two = 0x100, One = 0x200, WiiB = 0x400, WiiA = 0x800, Minus = 0x1000, Home = 0x8000
};

using MotionVector = std::array<float, 3>;
struct GamepadState {
    uint32_t id{};
    uint16_t buttons{};
    bool recenter{};
    // Missing controls are distinct from controls at rest.
    std::optional<float> triggers, shoulders; // right minus left
    std::optional<float> stickX, stickY;      // right/down positive
    std::optional<MotionVector> accel, gyro;  // m/s² and rad/s in SDL coordinates
};

enum class TiltSource { Auto, Sensor, Triggers, RightStickY, RightStickX, Shoulders, Keyboard, Disabled };
enum class PointerSource { Auto, Mouse, Gyro, RightStick, Disabled };
struct MotionSettings {
    TiltSource tilt = TiltSource::Auto;
    PointerSource pointer = PointerSource::Auto;
    float tiltGain = 1, sensitivity = 1.5f, stickDeadzone = .2f, gyroDeadzone = .008f;
    bool invertTilt{}, invertX{}, invertY{}, keyboard = true;
    bool operator==(const MotionSettings&) const = default;
};

struct Pointer { float x{}, y{}; }; // [-1, 1], right/down positive
struct MotionSample {
    MotionVector gravity{0, 0, 1}; // WPAD axes in g
    std::optional<Pointer> pointer;
    bool mouse{};
};

class GyroCalibration {
public:
    // No result until at least two uninterrupted seconds of stationary samples.
    std::optional<MotionVector> Sample(const GamepadState& pad, float dt);
    float Seconds() const { return seconds; }
private:
    MotionVector sum{};
    float seconds{};
    unsigned samples{};
};

class MotionState {
public:
    void Calibrate();
    TiltSource Tilt() const { return tilt; }
    PointerSource Aim() const { return pointer; }
    MotionSample Update(const MotionSettings& settings, const GamepadState& pad, float seconds,
                        int keyboardTilt, bool recenter, std::optional<Pointer> mouse);
private:
    std::optional<GyroCalibration> calibration;
    MotionVector bias{};
    uint32_t device{};
    TiltSource tilt = TiltSource::Disabled;
    PointerSource pointer = PointerSource::Disabled;
    float simulated{};
    MotionVector acceleration{0, 9.80665f, 0};
    Pointer position{};
    bool centerDown{};
};
}
