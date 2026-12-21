// SPDX-License-Identifier: GPL-3.0-only
#include "guest_abi/guest_abi.h"
#include "runtime/cpu.h"
#include "runtime/devices/wpad.h"
#include "runtime/rk5e01.h"
#include <cstring>
#include <iostream>

int main() {
    using namespace key::runtime;
    using namespace key::runtime::rk5e01;
    try {
        Memory::Init(256);
        static uint64_t ns = 0;
        ResetCpu([] { return ns; });
        ResetWpad(true);
        static unsigned connections = 0, samples = 0;
        TranslatedFunctionRegistry::Register({.address = 0x80004000, .rawCpuInvoker = [](CpuContext* ctx) {
            if (ctx->gpr[3] || (ctx->msr & 0x8000) || ctx->gpr[4] != (connections ? UINT32_MAX : 0))
                throw std::runtime_error("Invalid connection callback");
            ++connections;
            ctx->gpr[8] = 999;
        }, .kind = FunctionKind::Native});
        TranslatedFunctionRegistry::Register({.address = 0x80004004, .rawCpuInvoker = [](CpuContext* ctx) {
            if (!connections || ctx->gpr[3] || (ctx->msr & 0x8000))
                throw std::runtime_error("Invalid sampling callback");
            ++samples;
        }, .kind = FunctionKind::Native});
        TranslatedFunctionRegistry::Finalize();
        CpuContext cpu{};
        unsigned channel = 2;
        const auto call = [&](uint32_t entry, uint32_t arg = 0, uint32_t extra = 0) {
            cpu.gpr[3] = channel;
            cpu.gpr[4] = arg;
            cpu.gpr[5] = extra;
            WpadCall(&cpu, entry);
            return cpu.gpr[3];
        };
        call(WPADInit);
        if (call(WPADGetStatus) != 3 || call(WPADProbe, 4) != UINT32_MAX || Memory::Read32(4) != 253)
            throw std::runtime_error("Expected disconnected remote");
        if (call(WPADSetSamplingCallback, 0x80004000) || call(WPADSetSamplingCallback) != 0x80004000)
            throw std::runtime_error("Callback exchange");
        call(WPADSetAutoSamplingBuf, 8, 2);
        if (Memory::Read16(8+40) != 0xFDFF || Memory::Read16(8+82) != 0xFDFF)
            throw std::runtime_error("Invalid WPAD report layout");
        Memory::Write32(248, 0x12345678);
        bool rejected = false;
        try { call(WPADRead, 248); } catch (const Memory::AccessViolation&) { rejected = true; }
        if (!rejected || Memory::Read32(248) != 0x12345678) throw std::runtime_error("Partial WPAD report");
        channel = 0;
        if (call(WPADProbe,4) || Memory::Read32(4)) throw std::runtime_error("Missing keyboard Remote");
        call(WPADSetConnectCallback,0x80004000);
        call(WPADSetSamplingCallback,0x80004004);
        call(WPADSetAutoSamplingBuf,8,2);
        WpadKey(0x26,true); // Up maps to the physical Right button.
        WpadKey(0x20,true);
        WpadKey(0x20,false);
        PollWpad(cpu);
        if (connections || samples) throw std::runtime_error("Callback with interrupts masked");
        cpu.msr = 0x8000;
        PollWpad(cpu);
        PollWpad(cpu);
        call(WPADRead,128);
        if (connections != 1 || samples != 1 || cpu.gpr[8] || Memory::Read16(8) != 0x102 ||
            Memory::Read16(128) != 0x102 || Memory::Read16(168) || Memory::Read16(90) != 0xFC)
            throw std::runtime_error("Short press, cadence or callback isolation");
        for (unsigned i=1; i<=6; ++i) {
            ns += 5000000;
            PollWpad(cpu);
            if (Memory::Read16(8 + i%2*42) != (i<6 ? 0x102 : 2))
                throw std::runtime_error("Hold, release or ring wrap");
        }
        ReleaseWpadKeys();
        ns += 5000000;
        PollWpad(cpu);
        if (Memory::Read16(50) || samples != 8) throw std::runtime_error("Focus loss or ring wrap");
        WpadKey(0x0D,true); // Enter opens the skip prompt via Wii +.
        WpadKey(0x0D,false);
        ns += 5000000;
        PollWpad(cpu);
        if (Memory::Read16(8) != 0x10) throw std::runtime_error("Wii Remote Plus mapping");
        call(WPADDisconnect);
        ns += 5000000;
        PollWpad(cpu);
        if (connections != 2 || samples != 9 || call(WPADProbe) != UINT32_MAX)
            throw std::runtime_error("Disconnect callback");

        static GamepadState pad;
        ResetWpad(true, {}, [] { return pad; });
        call(WPADInit);
        call(WPADSetAutoSamplingBuf, 8, 1);
        const auto read = [&] {
            ns += 5000000;
            PollWpad(cpu);
            call(WPADRead, 128);
            if (std::memcmp(Memory::GetPointer(8,42), Memory::GetPointer(128,42), 42))
                throw std::runtime_error("WPADRead differs from automatic sample");
        };
        WpadMouse(Pointer{}, true);
        WpadKey('E',true);
        read();
        if (Memory::Read16(128) || Memory::Read32(132) || Memory::Read16(142) != 0xFF00)
            throw std::runtime_error("Core report leaked motion or click");
        call(WPADSetDataFormat, 1);
        call(WPADGetAccGravityUnit, 0, 192);
        read();
        if (Memory::Read16(192) != 100 || int16_t(Memory::Read16(132)) != -61 ||
            Memory::Read16(134) != 80 || Memory::Read16(140))
            throw std::runtime_error("Tilt or gravity unit mismatch");
        WpadKey('E',false);
        call(WPADSetDataFormat, 2);
        read();
        if (Memory::Read16(128) || Memory::Read16(140) || Memory::Read16(134) != 100)
            throw std::runtime_error("DPD disabled or tilt release");
        call(WPADControlDpd, 1);
        read();
        if (Memory::Read16(128) != WiiA || Memory::Read16(136) != 448 || Memory::Read16(138) != 486 ||
            Memory::Read16(140) != 8 || Memory::Read16(142) || Memory::Read16(144) != 576 ||
            Memory::Read16(150) != 0x100 || Memory::Read16(158) != 0xFF00 || Memory::Read16(166) != 0xFF00)
            throw std::runtime_error("IR center, trace IDs or click");
        WpadMouse(Pointer{1,-1}, false);
        read();
        if (Memory::Read16(128) || Memory::Read16(136) != 222 || Memory::Read16(138) != 711)
            throw std::runtime_error("IR corner projection");
        WpadMouse({}, false);
        read();
        if (Memory::Read16(140) || Memory::Read16(142) != 0xFF00)
            throw std::runtime_error("Mouse left window");
        WpadMouse(Pointer{}, true);
        WpadKey(0x20,true);
        pad = {.id = 1, .buttons = One, .triggers = 1, .stickX = 1, .stickY = 0};
        read();
        if (Memory::Read16(128) != (One|Two) || Memory::Read16(136) >= 448 || !Memory::Read16(132))
            throw std::runtime_error("Mixed buttons, trigger tilt or mouse leaked into stick aim");
        WpadKey('R',true);
        read();
        if (Memory::Read16(136) != 448) throw std::runtime_error("R recenter");
        pad = {};
        read();
        if (Memory::Read16(128) != (Two|WiiA) || Memory::Read16(132) || Memory::Read16(136) != 448)
            throw std::runtime_error("Pad disconnect did not restore keyboard and mouse");
        WpadFocus(false);
        pad = {.id = 2, .buttons = One, .triggers = 1, .stickX = 1, .stickY = 1};
        WpadKey('Q',true);
        WpadMouse(Pointer{}, true);
        read();
        if (Memory::Read16(128) || Memory::Read16(132) || Memory::Read16(140))
            throw std::runtime_error("Background input");
        WpadFocus(true);
        read();
        if (Memory::Read16(128) != One || !Memory::Read16(140)) throw std::runtime_error("Focus regain");
        pad = {};
        auto keys = DefaultKeys;
        keys[4] = 'Q';
        ConfigureWpad({.keyboard = false}, keys);
        WpadKey('Q', true);
        read();
        if (Memory::Read16(128) != Two || Memory::Read16(132))
            throw std::runtime_error("Remapped keyboard input or disabled motion helper");
        ConfigureWpad({}, DefaultKeys);
        read();
        if (Memory::Read16(128)) throw std::runtime_error("Reconfigure left a stuck button");
        Memory::Reset();
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
