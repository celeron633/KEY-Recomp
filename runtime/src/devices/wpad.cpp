// SPDX-License-Identifier: GPL-3.0-only
// Sideways Remote mapping and callback delivery adapted from the old WPAD bridge.
#include "runtime/devices/wpad.h"
#include "runtime/rk5e01.h"
#include "guest_abi/guest_abi.h"
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

namespace key::runtime {
namespace {
struct Channel {
    uint32_t connect{}, extension{}, sampling{}, format{};
    uint32_t buffer{}, count{}, index{};
    bool connected{}, announced{}, dpd{};
};
std::array<Channel, 4> channels;
bool initialized = false, polling = false, enabled = false, focused = true;
constexpr uint32_t NoController = 0xFFFFFFFF, DeviceNone = 253;
constexpr unsigned ReportSize = 0x2A;
constexpr uint64_t TimeBase = 60750000, SamplePeriod = TimeBase / 200;
constexpr int GravityUnit = 100;
uint64_t nextSample;
GamepadReader readGamepad;
MotionSettings settings;

// KPAD may consume only the latest report once per video frame. Stretch
// a short Win32 tap across six 5 ms samples so it survives that read.
struct Buttons {
    uint16_t held{};
    std::array<uint16_t,6> taps{};
    void Set(uint16_t buttons) {
        for (auto& tap : taps) tap |= buttons & ~held;
        held = buttons;
    }
    uint16_t Read() {
        const auto value = held | taps.front();
        std::shift_left(taps.begin(), taps.end(), 1);
        taps.back() = 0;
        return value;
    }
};
struct RemoteSample {
    uint16_t buttons{};
    MotionSample sensors;
    bool confirm{};
};
struct HostInput {
    Buttons keys, padButtons;
    uint32_t padId{};
    MotionState motion;
    std::optional<Pointer> mouse;
    bool left{}, right{}, recenter{}, mouseDown{}, mousePressed{};

    RemoteSample Sample(const GamepadState& pad, float dt, bool dpd) {
        if (padId != pad.id) {
            padId = pad.id;
            padButtons = {};
        }
        padButtons.Set(pad.buttons);
        RemoteSample out;
        out.buttons = keys.Read() | padButtons.Read();
        out.sensors = motion.Update(settings, pad, dt, int(right) - int(left), std::exchange(recenter, false), mouse);
        out.confirm = dpd && out.sensors.mouse && (mouseDown || mousePressed);
        mousePressed = false;
        return out;
    }
};
HostInput input;
RemoteSample sample;

uint16_t Button(uint32_t key) {
    switch (key) {
    case VK_LEFT: return MoveLeft;
    case VK_RIGHT: return MoveRight;
    case VK_UP: return MoveUp;
    case VK_DOWN: return MoveDown;
    case VK_SPACE: return Two;
    case VK_CONTROL: return One;
    case 'X': return WiiA;
    case 'Z': return WiiB;
    case VK_RETURN: return Plus;
    case VK_TAB: return Minus;
    case VK_F1: return Home;
    default: return 0;
    }
}

void Report(uint32_t address, const Channel& channel) {
    if (!address) throw std::runtime_error("Missing WPAD report");
    auto* p = Memory::GetPointer(address, ReportSize);
    std::memset(p, 0, ReportSize);
    if (!channel.connected) {
        p[0x28] = DeviceNone;
        p[0x29] = 0xFF;
        return;
    }
    const auto& sensors = sample.sensors;
    const bool ir = channel.format == 2 && channel.dpd && sensors.pointer;
    Memory::Write16(address, sample.buttons | (ir && sample.confirm ? WiiA : 0));
    if (channel.format >= 1) {
        for (unsigned i = 0; i < 3; ++i) {
            const float raw = sensors.gravity[i] * GravityUnit;
            const auto value = std::isfinite(raw) ? std::lround(std::clamp(raw, -32768.f, 32767.f)) : 0;
            Memory::Write16(address + 2 + 2*i, uint16_t(value));
        }
    }
    for (unsigned i = 0; i < 4; ++i) p[14 + i*8] = 0xFF; // No IR targets.
    if (!ir) return;
    // RK5E01 KPAD projects a 128-pixel sensor bar about (0, .20) in camera units.
    const auto x = std::lround(511.5f - 512.f * .44f * sensors.pointer->x);
    const auto y = std::lround(383.5f + 512.f * (.20f - .44f * sensors.pointer->y));
    for (unsigned i = 0; i < 2; ++i) {
        const auto at = address + 8 + i*8;
        Memory::Write16(at, x + (i ? 64 : -64));
        Memory::Write16(at + 2, y);
        Memory::Write16(at + 4, 8);
        p[14 + i*8] = i;
    }
}

void Callback(CpuContext& cpu, uint32_t address, uint32_t chan, uint32_t result, bool interrupt) {
    if (!address) return;
    auto scratch = cpu;
    if (interrupt) scratch.msr &= ~0x8000u;
    scratch.gpr[3] = chan;
    scratch.gpr[4] = result;
    CpuContextScope scope(&scratch);
    InvokeIndirectCpu(address, &scratch);
}
}

void ReleaseWpadKeys() {
    input = {};
    sample = {};
}

void WpadFocus(bool active) {
    focused = active;
    if (!active) ReleaseWpadKeys();
}

void ResetWpad(bool connected, MotionSettings config, GamepadReader read) {
    channels = {};
    enabled = connected;
    settings = config;
    readGamepad = read;
    focused = true;
    initialized = polling = false;
    nextSample = 0;
    ReleaseWpadKeys();
}

void WpadKey(uint32_t key, bool down) {
    if (!focused) return;
    if (key == 'Q') input.left = down;
    if (key == 'E') input.right = down;
    if (key == 'R' && down) input.recenter = true;
    if (key == 'C' && down) input.motion.Calibrate();
    const auto mask = Button(key);
    if (mask) input.keys.Set(down ? input.keys.held | mask : input.keys.held & ~mask);
}

void WpadMouse(std::optional<Pointer> position, bool down) {
    if (!focused) return;
    input.mouse = position;
    if (!position) input.mousePressed = false;
    else if (down && !input.mouseDown) input.mousePressed = true;
    input.mouseDown = down;
}

void PollWpad(CpuContext& cpu) {
    if (!initialized || polling || !(cpu.msr & 0x8000)) return;
    const auto now = PPC_ReadTimeBase();
    if (now < nextSample) return;
    const auto elapsed = nextSample ? now - nextSample + SamplePeriod : SamplePeriod;
    nextSample = now + SamplePeriod;
    struct Guard { Guard() { polling = true; } ~Guard() { polling = false; } } guard;
    auto& state = channels[0];
    if (state.connect && state.announced != state.connected) {
        state.announced = state.connected;
        Callback(cpu, state.connect, 0, state.connected ? 0 : NoController, true);
    }
    if (!state.connected) return;
    if (focused) sample = input.Sample(readGamepad ? readGamepad() : GamepadState{}, float(elapsed) / TimeBase,
                                       state.format == 2 && state.dpd);
    if (state.count) {
        Report(state.buffer + state.index * ReportSize, state);
        state.index = (state.index + 1) % state.count;
    }
    Callback(cpu, state.sampling, 0, 0, true);
}

void WpadCall(CpuContext* context, uint32_t entry) {
    using namespace rk5e01;
    auto& cpu = *context;
    auto& result = cpu.gpr[3];
    if (entry == WPADInit) {
        if (!initialized) channels[0].connected = enabled;
        initialized = true;
        return;
    }
    if (entry == WPADGetStatus) { result = initialized ? 3 : 0; return; }
    if (entry == WPADGetDpdSensitivity) { result = 3; return; }
    auto& channel = channels.at(result);
    const auto arg = cpu.gpr[4];
    switch (entry) {
    case WPADProbe:
        if (arg) Memory::Write32(arg, channel.connected ? 0 : DeviceNone);
        result = channel.connected ? 0 : NoController;
        return;
    case WPADRead: return Report(arg, channel);
    case WPADSetSamplingCallback: result = std::exchange(channel.sampling, arg); return;
    case WPADSetConnectCallback:
        result = std::exchange(channel.connect, arg);
        if (channel.connected && arg != result) channel.announced = false;
        return;
    case WPADSetExtensionCallback: result = std::exchange(channel.extension, arg); return;
    case WPADSetAutoSamplingBuf: {
        const auto count = arg ? cpu.gpr[5] : 0;
        if (arg) {
            if (!count || count > UINT32_MAX / ReportSize)
                throw std::runtime_error("Invalid WPAD sampling buffer");
            auto* data = Memory::GetPointer(arg, count * ReportSize);
            std::memset(data, 0, count * ReportSize);
            for (unsigned i = 0; i < count; ++i) {
                data[i*ReportSize + 40] = channel.connected ? 0 : DeviceNone;
                data[i*ReportSize + 41] = channel.connected ? 0xFC : 0xFF;
            }
        }
        channel.buffer = arg;
        channel.count = count;
        channel.index = 0;
        return;
    }
    case WPADSetDataFormat:
        if (arg > 2) throw std::runtime_error("Unsupported WPAD extension report");
        channel.format = arg;
        result = 0;
        return;
    case WPADGetDataFormat: result = channel.format; return;
    case WPADGetAccGravityUnit:
        Memory::GetPointer(cpu.gpr[5], 6);
        for (unsigned i = 0; i < 3; ++i) Memory::Write16(cpu.gpr[5] + 2*i, channel.connected ? GravityUnit : 0);
        return;
    case WPADIsDpdEnabled: result = channel.dpd; return;
    case WPADIsSpeakerEnabled: case WPADiGetMplsStatus: result = 0; return;
    case WPADControlMotor: return;
    case WPADDisconnect:
        if (channel.connected) ReleaseWpadKeys();
        channel.connected = channel.dpd = false;
        return;
    case WPADControlDpd: case WPADControlSpeaker: case WPADGetInfoAsync: {
        uint32_t status = channel.connected ? 0 : NoController;
        if (channel.connected && entry == WPADControlDpd) channel.dpd = arg != 0;
        if (channel.connected && entry == WPADControlSpeaker && arg) status = uint32_t(-3);
        if (channel.connected && entry == WPADGetInfoAsync) {
            auto* info = Memory::GetPointer(arg, 24);
            std::memset(info, 0, 24);
            Memory::Write32(arg, channel.dpd);
            info[20] = 4;
            info[21] = 1;
        }
        Callback(cpu, cpu.gpr[5], result, status, false);
        result = status;
        return;
    }
    default: throw std::runtime_error("Unknown WPAD entry");
    }
}
}
