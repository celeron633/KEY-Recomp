// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/input/motion.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
bool Near(float a, float b) { return std::abs(a - b) < .001f; }
}

int main() {
    using namespace key::runtime;
    try {
        MotionState motion;
        MotionSettings settings;
        GamepadState pad;
        const Pointer mouse{.5f, -.75f};
        const auto step = [&](float dt = .05f, int keys = 0, bool center = false) {
            return motion.Update(settings, pad, dt, keys, center, mouse);
        };
        auto sample = step();
        Check(sample.mouse && sample.pointer->x == mouse.x && sample.gravity == MotionVector{0,0,1}, "Mouse fallback");
        Check(!motion.Update(settings, pad, .01f, 0, false, Pointer{NAN,0}).pointer, "Invalid mouse input");
        pad = {.id = 1, .triggers = 1, .shoulders = -1, .stickX = 1, .stickY = -.1f};
        for (int i = 0; i < 10; ++i) sample = step();
        Check(Near(sample.gravity[1], -.76604f) && Near(sample.gravity[2], .64279f), "50 degree trigger tilt");
        Check(!sample.mouse && Near(sample.pointer->x, .75f) && !sample.pointer->y, "Right stick cursor and deadzone");
        Check(step(.05f,-1).gravity[1] > .6f && step().gravity[1] < -.76f, "Temporary keyboard override");
        Check(step(.05f,0,true).pointer->x == 0, "Keyboard recenter");
        pad.recenter = true;
        Check(step().pointer->x == 0 && step().pointer->x > 0, "Recenter only on press");
        pad.recenter = false;
        pad.triggers = 0;
        for (int i = 0; i < 10; ++i) sample = step();
        Check(Near(sample.gravity[1], 0) && Near(sample.gravity[2], 1), "Equal triggers cancel");
        pad.triggers.reset();
        sample = step();
        Check(sample.mouse && sample.gravity[1] == 0, "Stick Y takes tilt priority with deadzone");
        pad.stickY.reset();
        Check(step().gravity[1] < -.5f, "Automatic stick X tilt");
        pad.stickY = -1;
        settings.pointer = PointerSource::RightStick;
        sample = step();
        Check(!sample.mouse && sample.gravity[1] > 0 && sample.gravity[1] < .3f, "Reserve stick, ramp shoulders");
        settings.tilt = TiltSource::RightStickY;
        Check(step().mouse && step().gravity[1] > .6f, "Explicit stick tilt wins over aiming");
        settings.tilt = TiltSource::Sensor;
        Check(step().gravity[1] == 0, "Unavailable manual tilt must remain neutral");

        settings = {};
        pad.accel = MotionVector{9.80665f, 0, 4.903325f};
        pad.gyro = MotionVector{1, -2, 0};
        for (int i = 0; i < 10; ++i) sample = step();
        Check(Near(sample.gravity[0], .5f) && Near(sample.gravity[1], -1) && Near(sample.gravity[2], 0), "Sensor axes");
        Check(!sample.mouse && sample.pointer->x == 1 && Near(sample.pointer->y,-.75f), "Gyro sign and clamp");
        Check(Near(step(.5f).pointer->y,-.75f), "Stall integrated");
        settings.invertTilt = settings.invertX = settings.invertY = true;
        pad.id = 2;
        sample = step();
        Check(sample.gravity[1] > 0 && Near(sample.pointer->x,-.15f) && Near(sample.pointer->y,.075f),
              "Device change resets cursor and applies inversion");
        pad.gyro = MotionVector{.005f,0,0};
        Check(Near(step().pointer->y,.075f), "Gyro deadzone");
        pad.accel = MotionVector{0,9.80665f,0};
        pad.gyro = MotionVector{.04f,.02f,0};
        motion.Calibrate();
        for (int i = 0; i < 40; ++i) step(.03f);
        pad.accel = MotionVector{0,12,0};
        step(.03f);
        pad.accel = MotionVector{0,9.80665f,0};
        for (int i = 0; i < 40; ++i) sample = step(.03f);
        Check(Near(sample.pointer->x,-.15f), "Movement must restart calibration");
        for (int i = 0; i < 50; ++i) sample = step(.03f);
        Check(!sample.pointer->x && !sample.pointer->y, "Gyro bias correction and recenter");
        ++pad.id;
        Check(step().pointer->y > 0, "Calibration leaked across devices");
        pad.gyro = MotionVector{NAN,1,1};
        pad.accel = MotionVector{0,INFINITY,1};
        Check(step().mouse && std::isfinite(step().gravity[1]), "Bad sensors must fall back");
        settings.tilt = TiltSource::Disabled;
        settings.pointer = PointerSource::Disabled;
        sample = step(.05f,1);
        Check(!sample.pointer && sample.gravity == MotionVector{0,0,1}, "Disable motion");
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
