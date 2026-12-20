// SPDX-License-Identifier: GPL-3.0-only
#include "gx/texture.h"
#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>

namespace key::gx {
namespace {
using Color = std::array<uint8_t,4>;
uint16_t Word(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }
uint8_t Five(unsigned v) { return ((v & 31) << 3) | ((v & 31) >> 2); }
uint8_t Six(unsigned v) { return ((v & 63) << 2) | ((v & 63) >> 4); }
Color Color16(uint16_t value, unsigned format) {
    if (format == 0) {
        auto i = uint8_t(value);
        return {i,i,i,uint8_t(value >> 8)};
    }
    if (format == 1) return {Five(value >> 11),Six(value >> 5),Five(value),255};
    if (format != 2) throw std::runtime_error("Invalid GX TLUT format");
    if (value & 0x8000) return {Five(value >> 10),Five(value >> 5),Five(value),255};
    const auto alpha = value >> 12;
    return {uint8_t((value >> 8 & 15)*17),uint8_t((value >> 4 & 15)*17),
            uint8_t((value & 15)*17),uint8_t(alpha*255/7)};
}
Color Cmpr(const uint8_t* block, unsigned x, unsigned y) {
    const auto a = Word(block), b = Word(block+2);
    const auto index = (block[4+y] >> (6-2*x)) & 3;
    auto c = Color16(a,1);
    const auto d = Color16(b,1);
    if (!index) return c;
    if (index == 1) return d;
    // GX CMPR uses 5:3 interpolation and keeps the average RGB in transparent texels.
    const int weight = a <= b ? 4 : index == 2 ? 5 : 3;
    for (unsigned k = 0; k < 3; ++k) c[k] = (c[k]*weight + d[k]*(8-weight)) >> 3;
    if (a <= b && index == 3) c[3] = 0;
    return c;
}
}

TextureImage TextureImage::Decode(uint32_t image) {
    const auto width = (image & 1023)+1, height = ((image >> 10)&1023)+1, format = image >> 20;
    if (format > 6 && format != 8 && format != 9 && format != 14)
        throw std::runtime_error(std::format("Unsupported GX texture format {}", format));
    const auto cols = (format >= 3 && format <= 6) ? 4u : 8u;
    const auto rows = (format == 0 || format == 8 || format == 14) ? 8u : 4u;
    return {width,height,format, ((width+cols-1)/cols)*((height+rows-1)/rows)*(format == 6 ? 64u : 32u)};
}

std::vector<uint8_t> TextureImage::Rgba(std::span<const uint8_t> data,
                                        std::span<const uint8_t> palette, uint32_t paletteFormat) const {
    if (data.size() != bytes) throw std::runtime_error("GX texture exceeds RAM");
    const unsigned tw = (format >= 3 && format <= 6) ? 4 : 8;
    const unsigned th = (format == 0 || format == 8 || format == 14) ? 8 : 4;
    const auto pitch = (width + tw - 1) / tw;
    std::vector<uint8_t> rgba(width * height * 4);
    for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
        const auto* tile = data.data() + (y/th * pitch + x/tw) * (format == 6 ? 64 : 32);
        const unsigned i = (y%th)*tw + x%tw;
        Color c{};
        switch (format) {
        case 0: case 1: case 8: case 9: {
            const auto v = (format == 0 || format == 8) ? (tile[i/2] >> ((1-i%2)*4)) & 15 : tile[i];
            if (format < 8) c.fill(format == 0 ? v*17 : v);
            else {
                if (palette.size() < 2u*(v+1)) throw std::runtime_error("Missing GX palette entry");
                c = Color16(Word(palette.data()+2*v), paletteFormat);
            }
            break;
        }
        case 2: c.fill((tile[i] & 15)*17); c[3] = (tile[i] >> 4)*17; break;
        case 3: case 4: case 5: c = Color16(Word(tile+2*i),format-3); break;
        case 6: c = {tile[2*i+1],tile[2*i+32],tile[2*i+33],tile[2*i]}; break;
        case 14: c = Cmpr(tile + 8*((y%8)/4*2 + (x%8)/4),x%4,y%4); break;
        default: throw std::runtime_error("Invalid GX image descriptor");
        }
        std::copy(c.begin(),c.end(),rgba.data() + (y*width+x)*4);
    }
    return rgba;
}
}
