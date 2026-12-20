// SPDX-License-Identifier: GPL-3.0-only
// RK5E01 core Wii Remote reports, with all four channels disconnected.
#include "runtime/devices/wpad.h"
#include "runtime/rk5e01.h"
#include "guest_abi/guest_abi.h"
#include <array>
#include <cstring>
#include <utility>

namespace key::runtime {
namespace {
struct Channel {
    uint32_t connect{}, extension{}, sampling{}, format{};
};
std::array<Channel, 4> channels;
bool initialized = false;
constexpr uint32_t NoController = 0xFFFFFFFF, DeviceNone = 253;

void EmptyReports(uint32_t output, uint32_t count) {
    if (!output || !count || count > UINT32_MAX / 0x2A)
        throw std::runtime_error("Invalid WPAD report buffer");
    auto* bytes = Memory::GetPointer(output, count * 0x2A);
    std::memset(bytes, 0, count * 0x2A);
    for (uint32_t i = 0; i < count; ++i) {
        bytes[i * 0x2A + 0x28] = DeviceNone;
        bytes[i * 0x2A + 0x29] = 0xFF;
    }
}
}

void WpadCall(CpuContext* context, uint32_t entry) {
    using namespace key::runtime::rk5e01;
    auto& cpu = *context;
    auto& result = cpu.gpr[3];
    if (entry == WPADInit) { initialized = true; return; }
    if (entry == WPADGetStatus) { result = initialized ? 3 : 0; return; }
    if (entry == WPADGetDpdSensitivity) { result = 3; return; }
    auto& channel = channels.at(result);
    const auto arg = cpu.gpr[4];
    switch (entry) {
    case WPADProbe:
        if (arg) Memory::Write32(arg, DeviceNone);
        result = NoController;
        return;
    case WPADRead: return EmptyReports(arg, 1);
    case WPADSetSamplingCallback: result = std::exchange(channel.sampling, arg); return;
    case WPADSetConnectCallback: result = std::exchange(channel.connect, arg); return;
    case WPADSetExtensionCallback: result = std::exchange(channel.extension, arg); return;
    case WPADSetAutoSamplingBuf:
        if (arg) EmptyReports(arg, cpu.gpr[5]);
        return;
    case WPADSetDataFormat:
        if (arg > 2) throw std::runtime_error("Unsupported WPAD extension report");
        channel.format = arg;
        result = 0;
        return;
    case WPADGetDataFormat: result = channel.format; return;
    case WPADGetAccGravityUnit:
        std::memset(Memory::GetPointer(cpu.gpr[5], 6), 0, 6);
        return;
    case WPADIsSpeakerEnabled: case WPADIsDpdEnabled: case WPADiGetMplsStatus:
        result = 0;
        return;
    case WPADControlMotor: case WPADDisconnect: return;
    case WPADControlDpd: case WPADControlSpeaker: case WPADGetInfoAsync:
        if (const auto callback = cpu.gpr[5]) {
            auto scratch = cpu;
            scratch.gpr[4] = NoController;
            CpuContextScope scope(&scratch);
            InvokeIndirectCpu(callback, &scratch);
        }
        result = NoController;
        return;
    default: throw std::runtime_error("Unknown WPAD entry");
    }
}
}
