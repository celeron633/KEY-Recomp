// SPDX-License-Identifier: GPL-3.0-only
#include "gx/xfb.h"
#include "gx/texture.h"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {
unsigned checks;
void Check(bool value, const char* why) { ++checks; if (!value) throw std::runtime_error(why); }
template<class F> void Throws(F fn) {
    bool threw = false; try { fn(); } catch (const std::runtime_error&) { threw = true; }
    Check(threw, "invalid copy/conversion must fail");
}

void TestTextureCopy() {
    using namespace key::gx;
    std::array<uint32_t,256> bp{};
    bp[0x49] = 2 | (1 << 10);
    bp[0x4A] = 11 | (9 << 10);
    bp[0x4D] = 5;
    const auto copy = TextureCopy::Decode(bp,0x10263,false);
    Check(copy.width == 6 && copy.height == 5 && copy.rowBytes == 128 &&
          copy.stride == 160 && copy.bytes == 288, "Half-scale cropped texture layout");
    std::vector<uint8_t> efb(16*12*4);
    for (unsigned y = 0; y < 12; ++y) for (unsigned x = 0; x < 16; ++x) {
        auto* p = efb.data() + (y*16 + x)*4;
        p[0] = 2*x; p[1] = 4*y; p[2] = x*y; p[3] = 17;
    }
    std::vector<uint8_t> ram(copy.bytes,0xCD);
    const auto initial = ram;
    Throws([&] { copy.WriteRgba8(efb,16,12,true,std::span(ram).first(copy.bytes-1)); });
    Throws([&] { copy.WriteRgba8(efb,16,10,true,ram); });
    Check(ram == initial, "Invalid texture copy partially committed");
    copy.WriteRgba8(efb,16,12,true,ram);
    Check(ram[0] == 17 && ram[1] == 5 && ram[32] == 6 && ram[33] == 4,
          "2x2 filter, alpha and source origin");
    Check(std::all_of(ram.begin()+128,ram.begin()+160,[](auto v){return v==0xCD;}),
          "Stride padding was overwritten");
    Check(ram[287] == 119, "Partial tile did not clamp the edge");
    ram.erase(ram.begin()+128,ram.begin()+160);
    const auto rgba = TextureImage::Decode((6<<20) | (4<<10) | 5).Rgba(ram);
    for (unsigned y = 0; y < 5; ++y) for (unsigned x = 0; x < 6; ++x) {
        const auto* p = rgba.data() + (y*6+x)*4;
        Check(p[0] == 5+4*x && p[1] == 6+8*y && p[3] == 17, "Copied texture round trip");
    }
}
}
int main() {
    try {
        TestTextureCopy();
        std::array<uint32_t, 256> bp{};
        bp[0x4A] = (479 << 10) | 639; bp[0x4B] = 0x10096860 >> 5;
        bp[0x4D] = 40; bp[0x4E] = 256;
        auto copy = key::gx::XfbCopy::Decode(bp, 0x4803);
        Check(copy.address == 0x10096860 && copy.width == 640 && copy.height == 480 &&
              copy.stride == 1280 && copy.bytes == 614400, "RK5E01 copy register layout");
        Check(key::gx::XfbCopy::Decode(bp,0x4003).bytes == copy.bytes, "display copy without clear uses the same XFB layout");
        for (const auto control : {0x803u, 0x4883u, 0x4A03u, 0x5803u})
            Throws([&] { key::gx::XfbCopy::Decode(bp, control); });
        bp[0x4E] = 128; Throws([&] { key::gx::XfbCopy::Decode(bp, 0x4803); });
        bp[0x4E] = 256; bp[0x4D] = 41; Throws([&] { key::gx::XfbCopy::Decode(bp, 0x4803); });
        bp[0x4D] = 40; bp[0x4B] = 0xFFFFFF; Throws([&] { key::gx::XfbCopy::Decode(bp, 0x4803); });
        bp[0x4B]=0x100000>>5; bp[0x4D]=82;
        auto texture=key::gx::TextureCopy::Decode(bp,0x63,false);
        Check(texture.format==6 && texture.width==640 && texture.height==480 &&
              texture.rowBytes==10240 && texture.stride==2624 && texture.rows==120,
              "texture layout decodes rotated target format and tile-row stride");
        texture=key::gx::TextureCopy::Decode(bp,0x263,false);
        Check(texture.width==320 && texture.height==240 && texture.rowBytes==5120 && texture.rows==60,
              "half-scale texture copy halves dimensions before tiling");
        texture=key::gx::TextureCopy::Decode(bp,0x8003,false);
        Check(texture.format==0 && texture.rowBytes==2560 && texture.rows==60,
              "intensity copy uses I4 tiling");
        texture=key::gx::TextureCopy::Decode(bp,0x63,true);
        Check(texture.format==0x16,"depth source selects Z24X8 copy format");
        Throws([&] { key::gx::TextureCopy::Decode(bp,0x4003,false); });
        Throws([&] { key::gx::TextureCopy::Decode(bp,0xE3,false); });
        bp[0x4B]=0xFFFFFF;
        Throws([&] { key::gx::TextureCopy::Decode(bp,0x63,false); });
        // Cross both tile and row boundaries; padding pixels must not escape.
        copy = {0, 6, 5, 12, 60};
        std::vector<uint8_t> tiled(256, 0xFF);
        const std::array<std::array<uint8_t, 3>, 5> colors{{{0,0,0},{255,255,255},{255,0,0},{0,255,0},{0,0,255}}};
        const std::array<std::array<uint8_t, 4>, 5> expected{{{16,128,16,128},{235,128,235,128},
            {82,90,82,239},{144,54,144,34},{41,239,41,110}}};
        for (unsigned y = 0; y < 5; ++y) for (unsigned x = 0; x < 6; ++x) {
            const auto at = ((y / 4) * 2 + x / 4) * 64 + ((y % 4) * 4 + x % 4) * 2;
            tiled[at + 1] = colors[y][0]; tiled[at + 32] = colors[y][1]; tiled[at + 33] = colors[y][2];
        }
        const auto encoded = key::gx::EncodeXfb(copy, tiled);
        std::vector<uint8_t> linear;
        for (auto rgb : colors) for (unsigned x = 0; x < 6; ++x)
            linear.insert(linear.end(), {rgb[0], rgb[1], rgb[2], 255});
        Check(key::gx::EncodeLinearXfb(copy, linear) == encoded, "Linear and tiled XFB conversion differ");
        Check(encoded.size() == 60, "XFB extent excludes tiled padding");
        for (unsigned y = 0; y < 5; ++y) for (unsigned x = 0; x < 6; x += 2)
            Check(std::equal(expected[y].begin(), expected[y].end(), encoded.begin() + y*12 + x*2),
                  "RGBA8 tiled samples become Y0 U Y1 V with Dolphin conversion coefficients");
        key::gx::XfbCopy pair{0,2,1,4,4};
        std::vector<uint8_t> mixed(64); mixed[1] = 255; mixed[35] = 255;
        Check(key::gx::EncodeXfb(pair, mixed) == std::vector<uint8_t>({82,164,41,174}),
              "chroma averages adjacent red and blue pixels");
        Throws([&] { key::gx::EncodeXfb(copy, std::span(tiled).first(255)); });
        copy.width = 5; Throws([&] { key::gx::EncodeXfb(copy, tiled); });
        std::cout << checks << " XFB layout/conversion checks passed\n";
    } catch (const std::exception& e) { std::cerr << "check " << checks << ": " << e.what() << '\n'; return 1; }
}
