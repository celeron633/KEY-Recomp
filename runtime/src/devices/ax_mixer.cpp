// SPDX-License-Identifier: GPL-3.0-only
// Synchronous AXWii command semantics adapted from WiiCompiled. See runtime/NOTICE.
#include "runtime/devices/ax_mailbox.h"
#include "runtime/memory.h"
#include "isa/big_endian.h"
#include <algorithm>
#include <stdexcept>

namespace key::runtime {
namespace {
constexpr unsigned Samples = 96;
constexpr unsigned BusBytes = Samples * sizeof(int32_t);

uint32_t Address(const uint16_t* p) { return (uint32_t(p[0]) << 16) | p[1]; }

void StoreBus(uint32_t address, const std::array<int32_t, Samples>& bus) {
    auto* dst = Memory::GetPointer(address, BusBytes);
    for (unsigned i = 0; i < Samples; ++i) BigEndian::Write32(dst + i*4, bus[i]);
}

std::array<uint16_t, Samples> Ramp(uint16_t& previous, uint16_t target) {
    std::array<uint16_t, Samples> ramp;
    float current = previous;
    const float step = (float(target) - current) / Samples;
    for (auto& v : ramp) {
        current += step;
        v = uint16_t(std::clamp(current, 0.f, 65535.f));
    }
    previous = target;
    return ramp;
}
}

void AxMailbox::Execute(uint16_t cmd, const uint16_t* args) {
    auto& left = buses_[0];
    auto& right = buses_[1];
    switch (cmd) {
    case 0: { // SETUP: one signed start and delta per bus.
        const auto* src = Memory::GetPointer(Address(args), 6*(buses_.size()+remote_.size()));
        auto init = [&](auto& bus) {
            uint32_t start = BigEndian::Read32(src);
            const int16_t delta = BigEndian::Read16(src+4);
            src += 6;
            if (!start) bus.fill(0);
            else for (auto& v : bus) { v = int32_t(start); start += delta; }
        };
        for (auto& bus : buses_) init(bus);
        for (auto& bus : remote_) init(bus);
        break;
    }
    case 1: // ADD_TO_LR
    case 2: // SUB_TO_LR
    case 3: { // ADD_SUB_TO_LR uses separate L and R inputs.
        const auto* src = Memory::GetPointer(Address(args), cmd == 3 ? 2*BusBytes : BusBytes);
        for (unsigned i = 0; i < Samples; ++i) {
            const auto a = BigEndian::Read32(src+i*4);
            const auto b = cmd == 3 ? BigEndian::Read32(src+BusBytes+i*4) : a;
            left[i] += cmd == 2 ? -a : a;
            right[i] += cmd == 1 ? b : -b;
        }
        break;
    }
    case 4:
        ProcessVoices(Address(args));
        break;
    case 5: case 6: case 7: // MIX_AUX A/B/C
    case 8: case 9: { // UPL_AUX A/B + MIX_LRSC
        const bool lrsc = cmd >= 8;
        const unsigned aux = cmd - (lrsc ? 8 : 5);
        const auto out = Address(args+1);
        if (out) {
            for (unsigned i = 0; i < 3; ++i) StoreBus(out+i*BusBytes, buses_[3+3*aux+i]);
        }
        if (lrsc && Address(args+3)) StoreBus(Address(args+3), buses_[10+aux]);
        const auto ramp = Ramp(volume_[1+aux], args[0]);
        for (unsigned ch = 0; ch < (lrsc ? 4 : 3); ++ch) {
            const auto addr = lrsc ? Address(args+5+2*ch) : Address(args+3)+ch*BusBytes;
            const auto* src = Memory::GetPointer(addr, BusBytes);
            auto& dst = buses_[ch == 3 ? 9 : ch];
            for (unsigned i = 0; i < Samples; ++i) {
                const int32_t sample = BigEndian::Read32(src+i*4);
                dst[i] += uint32_t((int64_t(sample)*ramp[i]) >> 15);
            }
        }
        break;
    }
    case 10: { // COMPRESSOR: 11 attack curves followed by the release curves.
        auto over = [&](int32_t v) { return v > args[0] || v < -int(args[0]); };
        unsigned curve;
        if (std::ranges::any_of(left, over) || std::ranges::any_of(right, over)) {
            curve = compressor_;
            compressor_ = args[1];
        } else if (compressor_) {
            curve = 11 + --compressor_;
        } else break;
        const auto base = Address(args+2);
        const auto offset = curve*Samples*2;
        if (base > UINT32_MAX-offset) throw std::runtime_error("AX compressor address overflow");
        const auto* table = Memory::GetPointer(base+offset, Samples*2);
        for (unsigned i = 0; i < Samples; ++i) {
            const auto gain = BigEndian::Read16(table+i*2);
            left[i] = (int64_t(left[i])*gain) >> 15;
            right[i] = (int64_t(right[i])*gain) >> 15;
        }
        break;
    }
    case 11: case 12: { // OUTPUT / OUTPUT_DPL2
        const auto surround = Address(args+1);
        auto* dst = Memory::GetPointer(Address(args+3), Samples*4);
        if (surround) {
            StoreBus(surround, buses_[2]);
            if (cmd == 12) StoreBus(surround+BusBytes, buses_[9]);
        }
        const auto ramp = Ramp(volume_[0], args[0]);
        for (unsigned i = 0; i < Samples; ++i) {
            // OUTPUT replaces the accumulators. A later command sees clipped samples.
            auto scale = [&](int32_t v) {
                return std::clamp<int64_t>((int64_t(v)*ramp[i]) >> 15, -32768, 32767);
            };
            right[i] = scale(right[i]);
            left[i] = scale(left[i]);
            BigEndian::Write16(dst+i*4, right[i]);
            BigEndian::Write16(dst+i*4+2, left[i]);
        }
        break;
    }
    case 13: // WM_OUTPUT
        for (unsigned ch = 0; ch < 4; ++ch) {
            const auto& bus = remote_[ch*2];
            auto* dst = Memory::GetPointer(Address(args+2*ch), bus.size()*2);
            for (unsigned i = 0; i < bus.size(); ++i)
                BigEndian::Write16(dst+i*2, std::clamp(bus[i], -32768, 32767));
        }
        break;
    }
}
}
