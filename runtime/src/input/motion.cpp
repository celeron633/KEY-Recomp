// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/input/motion.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace key::runtime {
namespace {
constexpr float Gravity = 9.80665f;
bool Valid(const std::optional<MotionVector>& v) {
    return v && std::ranges::all_of(*v, [](float x) { return std::isfinite(x); });
}

TiltSource ChooseTilt(const MotionSettings& s, const GamepadState& pad) {
    using enum TiltSource;
    const bool automatic = s.tilt == Auto;
    if ((automatic || s.tilt == Sensor) && Valid(pad.accel)) return Sensor;
    if ((automatic || s.tilt == Triggers) && pad.triggers) return Triggers;
    const bool free = automatic && s.pointer != PointerSource::RightStick;
    if ((free || s.tilt == RightStickY) && pad.stickY) return RightStickY;
    if ((free || s.tilt == RightStickX) && pad.stickX) return RightStickX;
    if ((automatic || s.tilt == Shoulders) && pad.shoulders) return Shoulders;
    return Disabled;
}

PointerSource ChoosePointer(PointerSource request, const GamepadState& pad, TiltSource tilt) {
    using enum PointerSource;
    if (request == Mouse || request == Disabled) return request;
    if (request != RightStick && Valid(pad.gyro)) return Gyro;
    if (request == Gyro || tilt == TiltSource::RightStickX || tilt == TiltSource::RightStickY)
        return Mouse;
    if (request == Auto && tilt != TiltSource::Triggers) return Mouse;
    return pad.stickX && pad.stickY ? RightStick : Mouse;
}

float TiltInput(TiltSource source, const GamepadState& pad, float deadzone) {
    if (source == TiltSource::Triggers) return *pad.triggers;
    if (source == TiltSource::Shoulders) return *pad.shoulders;
    const float axis = source == TiltSource::RightStickX ? *pad.stickX : *pad.stickY;
    return std::copysign(std::clamp((std::abs(axis) - deadzone) / (1 - deadzone), 0.f, 1.f), axis);
}
}

void MotionState::Calibrate() {
    if (pointer == PointerSource::Gyro) calibration.emplace();
}

std::optional<MotionVector> GyroCalibration::Sample(const GamepadState& pad, float dt) {
    const auto length = [](const MotionVector& v) { return std::hypot(v[0], v[1], v[2]); };
    if (!(dt > 0 && dt <= .1f) || !Valid(pad.gyro) || !Valid(pad.accel) ||
        length(*pad.gyro) > .15f || std::abs(length(*pad.accel) - Gravity) > .7f) {
        *this = {};
        return {};
    }
    for (unsigned i = 0; i < 3; ++i) sum[i] += (*pad.gyro)[i] * dt;
    seconds += dt;
    if (++samples < 50 || seconds < 2) return {};
    MotionVector bias;
    for (unsigned i = 0; i < 3; ++i) bias[i] = sum[i] / seconds;
    return bias;
}

MotionSample MotionState::Update(const MotionSettings& s, const GamepadState& pad, float dt,
                                 int keyboardTilt, bool recenter, std::optional<Pointer> mouse) {
    if (device != pad.id) {
        *this = {};
        device = pad.id;
    }
    const auto source = ChooseTilt(s, pad);
    const auto aim = ChoosePointer(s.pointer, pad, source);
    if (!(dt > 0 && dt <= .1f)) dt = 0; // Never integrate through a stall.
    if (source != tilt || !dt) {
        simulated = 0;
        acceleration = {0, Gravity, 0};
    }
    if (aim != pointer) position = {};
    tilt = source;
    pointer = aim;

    MotionSample out;
    const float sign = s.invertTilt ? -1.f : 1.f;
    float angle = 0, radius = 1;
    if (tilt == TiltSource::Sensor) {
        const float blend = 1 - std::exp(-dt / .035f);
        for (unsigned i = 0; i < 3; ++i) acceleration[i] += blend * ((*pad.accel)[i] - acceleration[i]);
        angle = std::atan2(acceleration[0], acceleration[1]) * s.tiltGain;
        radius = std::hypot(acceleration[0], acceleration[1]) / Gravity;
        out.gravity[0] = acceleration[2] / Gravity;
    } else if (tilt != TiltSource::Disabled) {
        const float tau = tilt == TiltSource::Shoulders ? .13f : .035f;
        simulated += (TiltInput(tilt, pad, s.stickDeadzone) - simulated) * (1 - std::exp(-dt / tau));
        angle = std::clamp(simulated * s.tiltGain * 50.f, -90.f, 90.f) * std::numbers::pi_v<float> / 180;
    }
    if (keyboardTilt && s.tilt != TiltSource::Disabled) {
        out.gravity[0] = 0;
        radius = 1;
        angle = keyboardTilt * .65f;
    }
    out.gravity[1] = -sign * radius * std::sin(angle);
    out.gravity[2] = radius * std::cos(angle);

    const bool center = recenter || (pad.recenter && !centerDown);
    centerDown = pad.recenter;
    if (pointer != PointerSource::Gyro || !Valid(pad.accel)) calibration.reset();
    if (calibration) {
        if (const auto result = calibration->Sample(pad, dt)) {
            bias = *result;
            calibration.reset();
            position = {};
        }
    }
    if (pointer == PointerSource::Mouse) {
        if (mouse && std::abs(mouse->x) <= 1 && std::abs(mouse->y) <= 1) {
            out.pointer = mouse;
            out.mouse = true;
        }
    } else if (pointer != PointerSource::Disabled) {
        // SDL yaw and pitch are positive to the left and up.
        const bool gyro = pointer == PointerSource::Gyro;
        const auto move = [&](float value, float rate, bool invert) {
            if (center) return 0.f;
            if (calibration || std::abs(rate) <= (gyro ? s.gyroDeadzone : s.stickDeadzone)) return value;
            return std::clamp(value + rate * dt * s.sensitivity * (invert ? -1 : 1), -1.f, 1.f);
        };
        position.x = move(position.x, gyro ? bias[1] - (*pad.gyro)[1] : *pad.stickX, s.invertX);
        position.y = move(position.y, gyro ? bias[0] - (*pad.gyro)[0] : *pad.stickY, s.invertY);
        out.pointer = position;
    }
    return out;
}
}
