// SPDX-License-Identifier: GPL-3.0-only
// AXWii voice layout and arithmetic adapted from WiiCompiled. See runtime/NOTICE.
#include "runtime/devices/ax_mailbox.h"
#include "runtime/memory.h"
#include "isa/big_endian.h"
#include <algorithm>
#include <bit>
#include <format>
#include <stdexcept>

namespace key::runtime {
namespace {
struct WordPair {
    uint16_t hi, lo;
    uint32_t Get() const { return (uint32_t(hi)<<16) | lo; }
    void Set(uint32_t v) { hi = v>>16; lo = v; }
};
struct Volume { uint16_t level, delta; };
struct History { uint16_t fraction; std::array<int16_t,4> last; };
struct LowPass { uint16_t on; int16_t y; uint16_t a; int16_t b; };
struct Biquad { uint16_t on; int16_t x1, x2, y1, y2, b0, b1, b2, a1, a2; };

// HashEctor 4cc52064 omits the update fields and includes the full biquad.
struct Voice {
    WordPair next, self;
    uint16_t srcType, coefficientBank;
    WordPair control;
    uint16_t running, stream;
    Volume mixer[12];
    uint16_t delay[7];
    int16_t dpop[12];
    Volume envelope;
    uint16_t looping, format;
    WordPair loop, end, current;
    int16_t coefficients[16];
    uint16_t gain, predictor;
    int16_t y1, y2;
    WordPair ratio;
    History history;
    uint16_t loopPredictor;
    int16_t loopY1, loopY2;
    LowPass lowPass;
    Biquad biquad;
    uint16_t remote, remoteControl;
    Volume remoteMixer[8];
    int16_t remoteDpop[8];
    History remoteHistory;
    Biquad remoteFilter;
    uint16_t padding[2];
};
static_assert(sizeof(Voice) == 0x12C && offsetof(Voice, envelope) == 0x6A && offsetof(Voice, ratio) == 0xA6);
using Words = std::array<uint16_t, sizeof(Voice)/2>;

int16_t Clip(int64_t v) { return int16_t(std::clamp<int64_t>(v, -32768, 32767)); }

// DSP byte addresses select MEM1 or MEM2 independently of sample width.
uint8_t SampleByte(uint32_t address) {
    const auto physical = address & 0x10000000 ? address & 0x13FFFFFF : address & 0x01FFFFFF;
    return *Memory::GetPointer(physical, 1);
}

int16_t Decode(Voice& v) {
    if (!v.running) return 0;
    auto pos = v.current.Get() & 0x3FFFFFFF;
    const auto* coef = v.coefficients + 2*((v.predictor>>4)&7);
    int16_t sample;
    if (v.format == 0) {
        const auto byte = SampleByte(pos>>1);
        int nibble = pos & 1 ? byte & 15 : byte >> 4;
        if (nibble >= 8) nibble -= 16;
        const int64_t prediction = int64_t(coef[0])*v.y1 + int64_t(coef[1])*v.y2;
        const auto decoded = nibble*(1 << (v.predictor&15)) + ((prediction+1024)>>11);
        sample = int16_t(std::clamp<int64_t>(decoded, -32767, 32767));
    } else if (v.format == 0x19 || v.format == 0x0A) {
        const bool pcm8 = v.format == 0x19;
        const int16_t raw = pcm8 ? SampleByte(pos) : int16_t((SampleByte(pos*2)<<8) | SampleByte(pos*2+1));
        const int shift = pcm8 ? 0 : 11;
        sample = int16_t(((int64_t(int16_t(v.gain))*raw)>>shift) +
                         ((coef[0]*v.y1)>>shift) + ((coef[1]*v.y2)>>shift));
    } else throw std::runtime_error("Unsupported AX voice format");
    v.y2 = v.y1;
    v.y1 = sample;
    if (pos == (v.end.Get() & 0x3FFFFFFF)) {
        pos = v.loop.Get() & 0x3FFFFFFF;
        if (!v.looping) v.running = 0;
        else {
            v.predictor = v.loopPredictor & 0x7F;
            if (v.stream != 1) { v.y1 = v.loopY1; v.y2 = v.loopY2; }
        }
    } else {
        ++pos;
        if (!v.format && !(pos & 15)) {
            v.predictor = SampleByte(pos>>1) & 0x7F;
            pos += 2;
        }
    }
    v.current.Set(pos & 0x3FFFFFFF);
    return sample;
}

// Without a DSP coefficient ROM, use the AX linear fallback for polyphase SRC.
// Retain the four-sample history and fractional phase across 3 ms frames.
void Resample(auto& output, History& history, uint32_t ratio, auto read) {
    unsigned head = 0;
    auto& ring = history.last;
    for (auto& sample : output) {
        // AX uses an unsigned 16.16 step. A fractional carry can make the
        // advance 65536, and high-pitched voices legitimately exceed 4x.
        const uint64_t next = uint64_t(ratio) + history.fraction;
        for (uint32_t advance = uint32_t(next >> 16); advance; --advance) {
            ring[head] = read();
            head = (head+1)&3;
        }
        const auto phase = uint16_t(next);
        history.fraction = phase;
        sample = (int64_t(ring[head])*(65536-phase) + int64_t(ring[(head+1)&3])*phase) >> 16;
    }
    std::rotate(ring.begin(), ring.begin()+head, ring.end());
}

void Filter(auto& samples, LowPass& f) {
    for (auto& x : samples) x = f.y = Clip((int64_t(f.a)*x + f.b*f.y) >> 15);
}

void Filter(auto& samples, Biquad& f) {
    for (auto& x : samples) {
        int64_t sum = int64_t(f.b0)*x + int64_t(f.b1)*f.x1 + int64_t(f.b2)*f.x2 +
                      int64_t(f.a1)*f.y1 + int64_t(f.a2)*f.y2;
        sum *= 4;
        f.x2 = f.x1;
        f.x1 = x;
        f.y2 = f.y1;
        x = f.y1 = Clip((sum + ((sum & 0x10000) ? 0x8000 : 0x7FFF)) >> 16);
    }
}

void Mix(auto& bus, const auto& samples, Volume& gain, int16_t& dpop, bool ramp) {
    for (unsigned i = 0; i < samples.size(); ++i) {
        dpop = Clip((samples[i]*gain.level)>>15);
        bus[i] += uint32_t(dpop);
        if (ramp) gain.level += gain.delta;
    }
}
}

void AxMailbox::ProcessVoices(uint32_t address) {
    for (unsigned count = 0; address; ++count) {
        if (count >= 256) throw std::runtime_error("AX voice chain exceeds limit");
        auto* data = Memory::GetPointer(address, sizeof(Voice));
        Words words;
        for (unsigned i = 0; i < words.size(); ++i) words[i] = BigEndian::Read16(data+i*2);
        auto v = std::bit_cast<Voice>(words);
        const auto pb = address;
        address = v.next.Get();
        if (v.running != 1) continue;

        std::array<int16_t,96> samples;
        if (v.srcType == 2) {
            for (auto& sample : samples) sample = Decode(v);
            std::copy_n(samples.end()-4, 4, v.history.last.begin());
        } else {
            if (v.srcType > 2)
                throw std::runtime_error(std::format("Invalid AX voice SRC type={} ratio=0x{:08X} pb=0x{:08X}",
                                                     v.srcType,v.ratio.Get(),pb));
            Resample(samples, v.history, v.ratio.Get(), [&] { return Decode(v); });
        }
        for (auto& x : samples) {
            x = Clip((x*v.envelope.level)>>15);
            v.envelope.level += v.envelope.delta;
        }
        if (v.lowPass.on) Filter(samples, v.lowPass);
        if (v.biquad.on) Filter(samples, v.biquad);

        // Each group has L/R enable, stereo ramp, S enable and S ramp bits.
        constexpr unsigned shifts[]{0,16,21,26};
        for (unsigned group = 0; group < 4; ++group) {
            const auto bits = v.control.Get() >> shifts[group];
            for (unsigned ch = 0; ch < 3; ++ch) {
                const bool ramp = bits & (ch == 2 ? 16 : 4);
                if (!ramp && !(bits & (ch == 2 ? 8 : 1u<<ch))) continue;
                const auto volume = ch == 2 ? 8+group : 2*group+ch;
                Mix(buses_[group*3+ch], samples, v.mixer[volume], v.dpop[ch*4+group], ramp);
            }
        }
        if (v.remote) {
            if (v.remoteFilter.on == 2) Filter(samples, v.remoteFilter);
            else if (v.remoteFilter.on) {
                // The Remote IIR slot can also carry a four-word low-pass filter.
                auto& f = v.remoteFilter;
                LowPass low{f.on, f.x1, uint16_t(f.x2), f.y1};
                Filter(samples, low);
                f.x1 = low.y;
            }
            std::array<int16_t,18> down;
            unsigned index = 0;
            Resample(down, v.remoteHistory, 0x55555, [&] { return samples[index++]; });
            for (unsigned ch = 0; ch < 8; ++ch) {
                const auto mode = (v.remoteControl >> (ch*2)) & 3;
                if (mode) Mix(remote_[ch], down, v.remoteMixer[ch], v.remoteDpop[(ch%2)*4+ch/2], mode&2);
            }
        }
        words = std::bit_cast<Words>(v);
        for (unsigned i = 0; i < words.size(); ++i) BigEndian::Write16(data+i*2, words[i]);
    }
}
}
