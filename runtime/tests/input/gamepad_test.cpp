// SPDX-License-Identifier: GPL-3.0-only
#include "../../game/input/gamepad.h"
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_hints.h>
#include <iostream>
#include <stdexcept>

int main() {
    using namespace key::runtime;
    try {
        // Keep the synthetic device first even on a host with real controllers.
        for (auto hint : {SDL_HINT_JOYSTICK_HIDAPI, SDL_HINT_JOYSTICK_RAWINPUT, SDL_HINT_JOYSTICK_WGI,
                          SDL_HINT_XINPUT_ENABLED, SDL_HINT_JOYSTICK_DIRECTINPUT})
            SDL_SetHintWithPriority(hint, "0", SDL_HINT_OVERRIDE);
        GamepadInput input;
        input.Open();
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        const SDL_VirtualJoystickSensorDesc sensors[]{{SDL_SENSOR_GYRO, 200}, {SDL_SENSOR_ACCEL, 200}};
        desc.nsensors = 2;
        desc.sensors = sensors;
        const auto id = SDL_AttachVirtualJoystick(&desc);
        if (!id || input.Read().id != id) throw std::runtime_error("No virtual gamepad");
        auto* joystick = SDL_GetJoystickFromID(id);
        const MotionVector gyro{.5f, -.75f, 0}, accel{0, 9, 1};
        if (!joystick || !SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_SOUTH, true) ||
            !SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true) ||
            !SDL_SetJoystickVirtualButton(joystick, SDL_GAMEPAD_BUTTON_RIGHT_STICK, true) ||
            !SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTX, -32768) ||
            !SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, 32767) ||
            !SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTY, -32768) ||
            !SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768) ||
            !SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767) ||
            !SDL_SendJoystickVirtualSensorData(joystick, SDL_SENSOR_GYRO, 100, gyro.data(), 3) ||
            !SDL_SendJoystickVirtualSensorData(joystick, SDL_SENSOR_ACCEL, 100, accel.data(), 3))
            throw std::runtime_error("Virtual input failed");
        const auto pad = input.Read();
        if (pad.buttons != (Two | MoveLeft) || !pad.recenter || pad.stickX != 1 || pad.stickY != -1 ||
            pad.triggers != 1 || pad.shoulders != 1 || pad.accel != accel || pad.gyro != gyro)
            throw std::runtime_error("Incorrect gamepad sample");
        const auto raw = input.Poll();
        Controls controls;
        controls.pad[4] = LeftXMinus;
        controls.pad[5] = RightTrigger;
        controls.pad[6] = RightXPlus;
        controls.pad[7] = RightYMinus;
        const auto mapped = raw.Map(controls, {}, {raw.guid, {.1f,0,0}});
        if (mapped.buttons != (Two|One|WiiA|WiiB) || mapped.triggers || mapped.stickX ||
            mapped.stickY || !mapped.gyro || (*mapped.gyro)[0] != .4f)
            throw std::runtime_error("Remap, reserved axes or calibration");
        if (raw.Map(controls, {.tilt=TiltSource::Triggers}, {"different",{.1f,0,0}}).gyro != gyro ||
            !raw.Map(controls, {.tilt=TiltSource::Triggers}, {}).triggers)
            throw std::runtime_error("Explicit tilt or GUID mismatch");
        auto partial = raw;
        partial.axes[SDL_GAMEPAD_AXIS_LEFTX] = -.3f;
        partial.axes[SDL_GAMEPAD_AXIS_RIGHT_TRIGGER] = .6f;
        controls.stick = 25;
        controls.trigger = 70;
        if (partial.Map(controls, {}, {}).buttons != (Two|WiiA|WiiB))
            throw std::runtime_error("Custom stick or trigger activation");
        std::string name;
        const auto second = SDL_AttachVirtualJoystick(&desc);
        if (!second || input.Preview(input.Poll(), 1, name).state.id != second || input.Read().id != id ||
            !SDL_DetachVirtualJoystick(second) || input.Preview(input.Poll(), 0, name).state.id != id)
            throw std::runtime_error("Preview changed player or failed to reconnect");
        if (!SDL_DetachVirtualJoystick(id) || input.Read().id)
            throw std::runtime_error("Stale gamepad after detach");
    } catch (const std::exception& e) {
        std::cerr << e.what() << ": " << SDL_GetError() << '\n';
        return 1;
    }
}
