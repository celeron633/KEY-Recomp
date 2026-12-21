// SPDX-License-Identifier: GPL-3.0-only
#include "runtime/devices/audio_dma.h"
#include "runtime/devices/ax_mailbox.h"
#include "runtime/memory.h"
#include <algorithm>
#include <iostream>
#include <string_view>

namespace {
using namespace key::runtime;
constexpr uint32_t Setup = 0x400, Pb = 0x800, Out = 0x1000;
AxMailbox ax;
void Check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
void Send(std::initializer_list<uint16_t> list, unsigned outputs = 1) {
    unsigned at = 0x100;
    for (auto word : list) { Memory::Write16(at, word); at += 2; }
    ax.Send(0xBABE0000 | list.size());
    ax.Send(0x80000100);
    uint32_t mail;
    for (unsigned i = 0; i < outputs; ++i)
        Check(ax.Read(mail) && mail == 0xDCD10004, "missing AX sync");
    Check(ax.Read(mail) && mail == 0xDCD10002 && !ax.Read(mail), "missing AX yield");
}
void Reset() {
    Memory::Init(RamConfig(0x4000, 0x1000));
    ax.Start();
    uint32_t mail;
    Check(ax.Read(mail) && mail == 0xDCD10000, "missing AX init");
}
void Frame() {
    Send({0,0,Setup, 4,0,Pb, 11,0x8000,0,0,0,Out, 14});
}
void Voice(uint16_t format, uint32_t start, uint32_t end) {
    Memory::Write16(Pb+8, 2); // direct SRC
    Memory::Write32(Pb+12, 3); // main stereo
    Memory::Write16(Pb+16, 1);
    Memory::Write16(Pb+20, 0x8000);
    Memory::Write16(Pb+24, 0x4000);
    Memory::Write16(Pb+0x6A, 0x8000);
    Memory::Write16(Pb+0x70, format);
    Memory::Write32(Pb+0x72, start);
    Memory::Write32(Pb+0x76, end);
    Memory::Write32(Pb+0x7A, start);
    Memory::Write16(Pb+0x9E, format == 0x19 ? 0x100 : 0x800);
}

uint64_t ticks;
std::array<int16_t,16> played;
void Stereo() {
    Reset();
    Memory::Write32(Setup, 0x1234);
    Memory::Write16(Setup+4, -1);
    Memory::Write32(Setup+6, -40000);
    Memory::Write32(Setup+12, -777);
    Memory::Write32(Setup+54, 123);
    Send({0,0,Setup, 12,0x8000,0,0x2000,0,Out, 11,0x4000,0,0,0,0x1400, 14}, 2);
    Check(Memory::Read32(Out) == 0x80001234, "clipped big-endian R/L");
    Check(Memory::Read32(0x2000) == uint32_t(-777) && Memory::Read32(0x2180) == 123, "DPL2 side buses");
    Check(int16_t(Memory::Read16(0x1400+95*4)) == -16384, "second output uses clipped bus and volume ramp");

    AudioDma dma;
    dma.Configure(ResolveGuestRam, [] { return ticks; }, [](const uint8_t* data, uint32_t n) {
        if (n != 32) return false;
        played = DecodeAudioBlock(std::span<const uint8_t,32>(data,32));
        return true;
    });
    Check(dma.Write16(0xCC005032, Out) && dma.Write16(0xCC005036, 0x800C), "AID setup");
    ticks = 15188;
    Check(dma.Poll() && dma.Blocks() == 1, "AID fetch");
    for (unsigned i = 0; i < 8; ++i)
        Check(played[i*2] == 0x1234-int(i) && played[i*2+1] == -32768, "host stereo order");
}

void Voices() {
    Reset();
    Voice(0x0A, 0x08000000, 0x08000001); // PCM16 in MEM2, word units
    Memory::Write32(0x90000000, 0x2000E000);
    Frame();
    Check(Memory::Read32(Out) == 0x10002000 && Memory::Read32(Out+4) == 0xF000E000 &&
          Memory::Read32(Out+8) == 0 && !Memory::Read16(Pb+16), "PCM16 stop and silence");
    Check(Memory::Read32(Pb+0x7A) == 0x08000000, "end is inclusive");
    Reset();
    Voice(0x19, 0x3000, 0x3001);
    Memory::Write16(0x3000, 0x4080);
    Memory::Write16(Pb+0x6E, 1);
    Memory::Write32(Pb+12, 4);
    Memory::Write16(Pb+22, -1);
    Frame();
    Check(Memory::Read32(Out) == 0x20004000 && Memory::Read32(Out+4) == 0xC0008001, "PCM8 ramp");
    Check(Memory::Read16(Pb+20) == 0x8000-96 && Memory::Read16(Pb+82) == 0x8000+95 &&
          Memory::Read32(Pb+0x7A) == 0x3000 && Memory::Read16(Pb+16), "loop and de-pop writeback");

    Reset();
    Voice(0, 0x600F, 0x6013);
    Memory::Write8(0x3007, 0x0C);
    Memory::Write16(0x3008, 0x037F); // predictor 0, scale 8, then +7 and -1
    Frame();
    Check(int16_t(Memory::Read16(Out+2)) == -4 && Memory::Read16(Out+6) == 56 &&
          int16_t(Memory::Read16(Out+10)) == -8 && !Memory::Read16(Pb+16), "ADPCM header and nibbles");

    Reset();
    Voice(0x0A, 0x1800, 0x187F);
    for (unsigned i = 0; i < 128; ++i) Memory::Write16(0x3000+2*i, (i+1)*100);
    Memory::Write16(Pb+8, 1);
    Memory::Write32(Pb+0xA6, 0x8000);
    Frame();
    Check(Memory::Read32(Pb+0x7A) == 0x1830 && Memory::Read16(Out+95*4+2) == 4500, "half-rate SRC");
    Frame();
    Check(Memory::Read16(Out+2) == 4550, "SRC history across frames");
}

void HighRateVoices() {
    // Fountain Gardens: reproduce the observed ADPCM step and starting
    // fraction with one looping frame (14 nibbles, two samples per level).
    Reset();
    Voice(0, 0x6002, 0x600F);
    for (unsigned i = 0; i < 7; ++i) Memory::Write8(0x3001+i, (i+1)*0x11);
    Memory::Write16(Pb+8, 0);
    Memory::Write16(Pb+0x6E, 1);
    Memory::Write16(Pb+0xA0, 8);
    Memory::Write16(Pb+0xB4, 8);
    Memory::Write32(Pb+0xA6, 0x4A2AC);
    Memory::Write16(Pb+0xAA, 0x1BE0);
    Frame();
    Check(Memory::Read32(Pb+0x7A) == 0x600D && Memory::Read16(Pb+0xAA) == 0x1C60 &&
          Memory::Read16(Out+6) == 865 && Memory::Read16(Out+95*4+2) == 1052,
          "high-rate ADPCM loop, interpolation or phase");

    // RK5E01 uses type 0 at 0x5A827 on a 64-sample PCM16 voice.
    // A synthetic ramp makes a 4x cap or a missed loop visible in the output.
    for (uint16_t type : {0,1}) {
        Reset();
        Voice(0x0A, 0x08000000, 0x0800003F);
        for (unsigned i = 0; i < 64; ++i) Memory::Write16(0x90000000+2*i, (i+1)*100);
        Memory::Write16(Pb+8, type);
        Memory::Write16(Pb+0x6E, 1);
        Memory::Write32(Pb+0xA6, 0x5A827);
        Frame();
        // 96 outputs consume 543 inputs, leaving 3744/65536 of a sample.
        Check(Memory::Read32(Pb+0x7A) == 0x0800001F && Memory::Read16(Pb+0xAA) == 3744 &&
              Memory::Read16(Pb+0xAC) == 2800 && Memory::Read16(Pb+0xB2) == 3100,
              "high-rate SRC position or history");
        Check(Memory::Read16(Out+2) == 265 && Memory::Read16(Out+95*4+2) == 2805,
              "high-rate SRC interpolation");
        Frame();
        Check(Memory::Read16(Out+2) == 3371 && Memory::Read32(Pb+0x7A) == 0x0800003E &&
              Memory::Read16(Pb+0xAA) == 7488, "high-rate SRC phase across frames");
    }

    Reset();
    Voice(0x0A, 0x1800, 0x1800);
    Memory::Write16(Pb+8, 1);
    Memory::Write32(Pb+0xA6, 0xFFFFFFFF);
    Memory::Write16(Pb+0xAA, 1);
    Memory::Write16(Pb+0xAC, 123);
    Frame();
    Check(!Memory::Read16(Out+2) && !Memory::Read16(Pb+16), "SRC fractional carry wrapped to zero");

    Reset();
    Voice(0x0A, 0x1800, 0x1800);
    Memory::Write16(Pb+8, 3);
    Memory::Write32(Pb+0xA6, 0x10000);
    bool rejected = false;
    try { Frame(); }
    catch (const std::runtime_error& e) {
        rejected = std::string_view(e.what()).find("type=3 ratio=0x00010000 pb=0x00000800") != std::string_view::npos;
    }
    uint32_t mail;
    Check(rejected && !ax.Read(mail), "invalid SRC type diagnostic or unexpected sync");
}

void Effects() {
    Reset();
    Voice(0x0A, 0x1800, 0x1800);
    Memory::Write16(0x3000, 12000);
    constexpr uint32_t second = 0xA00;
    std::copy_n(Memory::GetPointer(Pb,0x12C), 0x12C, Memory::GetPointer(second,0x12C));
    Memory::Write32(Pb, second);
    Memory::Write16(Pb+0xBA, 1); // low pass, half gain
    Memory::Write16(Pb+0xBE, 0x4000);
    Memory::Write16(Pb+0xC2, 1); // biquad, half gain
    Memory::Write16(Pb+0xCC, 0x2000);
    Frame();
    Check(Memory::Read16(Out+2) == 15000 && Memory::Read16(Out) == 7500 &&
          !Memory::Read16(second+16), "linked voices accumulate after filtering");

    Reset();
    Memory::Write32(Setup+18, 12000); // AUX A left
    Memory::Write32(Setup+24, -4000);
    for (unsigned i = 0; i < 96; ++i) Memory::Write16(0x3000+i*2, 0x4000);
    Send({0,0,Setup, 5,0x8000,0,0x2000,0,0x2000, 10,10000,1,0,0x3000, 11,0x8000,0,0,0,Out, 14});
    Check(Memory::Read32(0x2000) == 12000 && Memory::Read32(0x2180) == uint32_t(-4000),
          "AUX upload before return");
    Check(Memory::Read32(Out) == 0xF8301770, "compressor attack on both channels");

    Reset();
    bool failed = false;
    try { Send({0,0,Setup, 11,0x8000,0,0,0,0x3FFE, 14}); }
    catch (const Memory::AccessViolation&) { failed = true; }
    uint32_t mail;
    Check(failed && !ax.Read(mail), "invalid output range must not publish sync");

    Reset();
    Memory::Write32(Pb, Pb);
    failed = false;
    try { Frame(); } catch (const std::runtime_error&) { failed = true; }
    Check(failed && !ax.Read(mail), "cyclic voice list must not hang or publish sync");
}
}

int main() {
    try {
        Stereo();
        Voices();
        HighRateVoices();
        Effects();
        Memory::Reset();
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
