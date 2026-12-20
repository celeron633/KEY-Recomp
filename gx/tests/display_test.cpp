// SPDX-License-Identifier: GPL-3.0-only
#include "gx/display.h"
#include <bit>
#include <iostream>
#include <stdexcept>

namespace {
using namespace key::gx;
void Check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
void TestDisplay() {
    D3D11Renderer renderer(16, 16, Adapter::Warp);
    std::array<uint8_t,64> texture{};
    for (unsigned i = 0; i < 16; ++i) {
        texture[2*i] = 255;
        texture[2*i+1] = i < 8 ? 255 : 0;
        texture[2*i+33] = i < 8 ? 0 : 255;
    }
    unsigned copies = 0;
    bool token = false, finish = false;
    Display display(renderer, {
        .read = [&](uint32_t at, uint32_t n) -> std::span<const uint8_t> {
            Check(at == 0x100 && n == 64, "Texture address or tile size");
            return texture;
        },
        .copy = [&](const XfbCopy& copy, auto pixels) {
            Check(copy.width == 16 && copy.height == 16 && copy.address == 0x200, "XFB parameters");
            Check(pixels[0] == 255 && pixels[2] == 0 && pixels[960] == 0 && pixels[962] == 255,
                  "Transformed quad or AR/GB tile order");
            ++copies;
        },
        .token = [&](uint16_t value, bool irq) { token = irq && value == 0x1204; },
        .finish = [&] { finish = true; }
    });
    CommandProcessor cp({}, [&](auto packet, const auto& vat) { display.Submit(packet, vat); });
    std::vector<uint8_t> stream;
    const auto word = [&](uint32_t v) {
        for (int shift = 24; shift >= 0; shift -= 8) stream.push_back(v >> shift);
    };
    auto bp = [&](uint32_t v) { stream.push_back(0x61); word(v); };
    auto xf = [&](uint32_t reg, uint32_t v) { stream.push_back(0x10); word(reg); word(v); };
    auto reg = [&](uint8_t r, uint32_t v) { stream.insert(stream.end(), {8, r}); word(v); };
    bp(0x48001200); bp(0xFE00000F); bp(0x48000004); bp(0x45000002);
    bp(0x00000011); bp(0x4100F4BD); bp(0x280003C0);
    bp(0xF33F0000); bp(0x2100F00F);
    xf(0x101A, std::bit_cast<uint32_t>(8.f)); xf(0x101B, std::bit_cast<uint32_t>(-8.f));
    xf(0x101D, std::bit_cast<uint32_t>(350.f)); xf(0x101E, std::bit_cast<uint32_t>(350.f));
    bp(0xC008248F); bp(0xC1082A70); bp(0xE40FF0FF); bp(0xE50FF0FF);
    bp(0x88600C03); bp(0x94000008);
    xf(0, 0x3F800000); xf(5, 0x3F800000);
    xf(0x1020, 0x3F000000); xf(0x1022, 0x3F800000); xf(0x1026, 1);
    reg(0x50, 0x200); reg(0x60, 1); reg(0x70, 0x41377008);
    stream.insert(stream.end(), {0x80, 0, 4});
    for (auto v : {0,1,3,2}) {
        for (float value : {(v & 1) ? 2.f : -2.f, (v & 2) ? -1.f : 1.f, float(v & 1), float(v >> 1)})
            word(std::bit_cast<uint32_t>(value));
    }
    bp(0x4A003C0F); bp(0x4B000010); bp(0x4D000001); bp(0x4E000100); bp(0x52004803);
    cp.Feed(stream);
    Check(copies == 1 && token && finish && cp.Stats().draws == 1, "PE events or quad count");
    Check(renderer.ReadRgba8()[0] == 0, "Clear must follow display copy");
    bool rejected = false;
    try { display.Submit(std::array<uint8_t,5>{0x61,0x52,0,0,0}, {}); }
    catch (const std::runtime_error&) { rejected = true; }
    Check(rejected && copies == 1, "Unsupported texture copy must fail");
}
}

int main() {
    try { TestDisplay(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
