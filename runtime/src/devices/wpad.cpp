// SPDX-License-Identifier: GPL-3.0-only
// Sideways Remote mapping and callback delivery adapted from the old WPAD bridge.
#include "runtime/devices/wpad.h"
#include "runtime/rk5e01.h"
#include "guest_abi/guest_abi.h"
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <array>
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
bool initialized = false, polling = false, keyboard = false;
constexpr uint32_t NoController = 0xFFFFFFFF, DeviceNone = 253;
constexpr unsigned ReportSize = 0x2A;
constexpr uint64_t SamplePeriod = 60750000 / 200;
uint64_t nextSample;
uint16_t held, sample;
// KPAD may consume only the latest report once per video frame. Stretch
// a short Win32 tap across six 5 ms samples so it survives that read.
std::array<uint16_t,6> taps;

uint16_t Button(uint32_t key) {
    switch (key) {
    case VK_LEFT: return 8;
    case VK_RIGHT: return 4;
    case VK_UP: return 2;
    case VK_DOWN: return 1;
    case VK_SPACE: return 0x100; // 2
    case VK_CONTROL: return 0x200; // 1
    case 'X': return 0x800; // A
    case 'Z': return 0x400; // B
    case VK_RETURN: return 0x10; // +
    case VK_TAB: return 0x1000; // -
    case VK_F1: return 0x8000;
    default: return 0;
    }
}

void Report(uint32_t address, bool connected) {
    if (!address) throw std::runtime_error("Missing WPAD report");
    auto* p = Memory::GetPointer(address, ReportSize);
    std::memset(p, 0, ReportSize);
    if (!connected) {
        p[0x28] = DeviceNone;
        p[0x29] = 0xFF;
        return;
    }
    Memory::Write16(address, sample);
    Memory::Write16(address + 6, 100); // Stationary, buttons facing up.
    for (unsigned i = 0; i < 4; ++i) p[14 + i*8] = 0xFF; // No IR targets.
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
    held = sample = 0;
    taps.fill(0);
}

void ResetWpad(bool keyboardConnected) {
    channels = {};
    keyboard = keyboardConnected;
    initialized = polling = false;
    nextSample = 0;
    ReleaseWpadKeys();
}

void WpadKey(uint32_t key, bool down) {
    const auto mask = Button(key);
    if (down) {
        for (auto& tap : taps) tap |= mask & ~held;
        held |= mask;
    } else held &= ~mask;
}

void PollWpad(CpuContext& cpu) {
    if (!initialized || polling || !(cpu.msr & 0x8000)) return;
    const auto now = PPC_ReadTimeBase();
    if (now < nextSample) return;
    nextSample = now + SamplePeriod;
    struct Guard { Guard() { polling = true; } ~Guard() { polling = false; } } guard;
    auto& state = channels[0];
    if (state.connect && state.announced != state.connected) {
        state.announced = state.connected;
        Callback(cpu, state.connect, 0, state.connected ? 0 : NoController, true);
    }
    if (!state.connected) return;
    sample = held | taps.front();
    std::shift_left(taps.begin(), taps.end(), 1);
    taps.back() = 0;
    if (state.count) {
        Report(state.buffer + state.index * ReportSize, true);
        state.index = (state.index + 1) % state.count;
    }
    Callback(cpu, state.sampling, 0, 0, true);
}

void WpadCall(CpuContext* context, uint32_t entry) {
    using namespace rk5e01;
    auto& cpu = *context;
    auto& result = cpu.gpr[3];
    if (entry == WPADInit) {
        if (!initialized) channels[0].connected = keyboard;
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
    case WPADRead: return Report(arg, channel.connected);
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
        for (unsigned i = 0; i < 3; ++i) Memory::Write16(cpu.gpr[5] + 2*i, channel.connected ? 100 : 0);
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
