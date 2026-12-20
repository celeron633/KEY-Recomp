// SPDX-License-Identifier: GPL-3.0-only
#include "gx/texture.h"
#include <algorithm>
#include <array>
#include <cstring>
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
// GX CMPR has four 4x4 sub-blocks per 8x8 tile. Decode the two
// endpoints and both interpolants once per sub-block, including the
// nonzero RGB carried by the transparent selector.
void DecodeCmpr(const uint8_t* block, uint8_t* dst, unsigned pitch, unsigned w, unsigned h) {
    const auto a = Word(block), b = Word(block+2);
    Color colors[]{Color16(a,1), Color16(b,1), {0,0,0,255}, {0,0,0,255}};
    for (unsigned k = 0; k < 3; ++k) {
        const unsigned x = colors[0][k], y = colors[1][k];
        colors[2][k] = a > b ? (5*x+3*y) >> 3 : (x+y) >> 1;
        colors[3][k] = a > b ? (3*x+5*y) >> 3 : (x+y) >> 1;
    }
    if (a <= b) colors[3][3] = 0;
    for (unsigned j = 0; j < h; ++j) {
        const auto v = block[4+j];
        const Color row[]{colors[v>>6], colors[(v>>4)&3], colors[(v>>2)&3], colors[v&3]};
        std::memcpy(dst+j*pitch, row, w*4);
    }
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
    if (format == 14 || format == 0) {
        const unsigned step = format == 14 ? 4 : 8;
        for (unsigned y = 0; y < height; y += step) for (unsigned x = 0; x < width; x += step) {
            const auto* tile = data.data() + (y/8 * pitch + x/8)*32;
            auto* dst = rgba.data() + (y*width+x)*4;
            const auto w = std::min(step, width-x), h = std::min(step, height-y);
            if (format == 14) {
                DecodeCmpr(tile + (y&4)*4 + (x&4)*2, dst, width*4, w, h);
            } else {
                // I4 replicates each nibble into all four components.
                for (unsigned j = 0; j < h; ++j) {
                    uint32_t row[8];
                    for (unsigned i = 0; i < 4; ++i) {
                        const auto v = tile[j*4+i];
                        row[2*i] = (v >> 4) * 0x11111111u;
                        row[2*i+1] = (v & 15) * 0x11111111u;
                    }
                    std::memcpy(dst+j*width*4, row, w*4);
                }
            }
        }
        return rgba;
    }
    for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
        const auto* tile = data.data() + (y/th * pitch + x/tw) * (format == 6 ? 64 : 32);
        const unsigned i = (y%th)*tw + x%tw;
        Color c{};
        switch (format) {
        case 1: case 8: case 9: {
            const auto v = format == 8 ? (tile[i/2] >> ((1-i%2)*4)) & 15 : tile[i];
            if (format == 1) c.fill(v);
            else {
                if (palette.size() < 2u*(v+1)) throw std::runtime_error("Missing GX palette entry");
                c = Color16(Word(palette.data()+2*v), paletteFormat);
            }
            break;
        }
        case 2: c.fill((tile[i] & 15)*17); c[3] = (tile[i] >> 4)*17; break;
        case 3: case 4: case 5: c = Color16(Word(tile+2*i),format-3); break;
        case 6: c = {tile[2*i+1],tile[2*i+32],tile[2*i+33],tile[2*i]}; break;
        default: throw std::runtime_error("Invalid GX image descriptor");
        }
        std::copy(c.begin(),c.end(),rgba.data() + (y*width+x)*4);
    }
    return rgba;
}
}
