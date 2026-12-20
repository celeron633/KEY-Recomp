// SPDX-License-Identifier: GPL-3.0-only
#include "gx/display.h"
#include <algorithm>
#include <bit>
#include <format>
#include <stdexcept>
#include <utility>

namespace key::gx {
namespace {
using Bytes = std::span<const uint8_t>;
float Float(const uint8_t* bytes) { return std::bit_cast<float>(GxBig32(bytes)); }

std::vector<uint8_t> Texture(const GxStream::Resolve& read, uint32_t base, uint32_t format,
                             uint32_t width, uint32_t height) {
    if (format != 0 && format != 6) throw std::runtime_error("Unsupported GX startup texture format");
    const auto tileWidth = format ? 4u : 8u;
    const auto tileHeight = format ? 4u : 8u;
    const auto pitch = (width + tileWidth - 1) / tileWidth;
    const auto bytes = pitch * ((height + tileHeight - 1) / tileHeight) * (format ? 64 : 32);
    const auto data = read(base, bytes);
    if (data.size() != bytes) throw std::runtime_error("GX texture exceeds RAM");
    std::vector<uint8_t> rgba(width * height * 4);
    for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
        const auto tile = (y / tileHeight) * pitch + x / tileWidth;
        auto* out = rgba.data() + (y * width + x) * 4;
        if (format == 6) {
            // GX RGBA8 has separate AR and GB planes per 4x4 tile.
            const auto i = tile * 64 + ((y % 4) * 4 + x % 4) * 2;
            out[0] = data[i+1]; out[1] = data[i+32]; out[2] = data[i+33]; out[3] = data[i];
        } else {
            const auto packed = data[tile * 32 + (y % 8) * 4 + (x % 8) / 2];
            std::fill_n(out, 4, ((x & 1) ? packed & 15 : packed >> 4) * 17);
        }
    }
    return rgba;
}
}

Display::Display(D3D11Renderer& renderer, Callbacks callbacks)
    : renderer_(renderer), callbacks_(std::move(callbacks)) {
    bp_[0xFE] = 0xFFFFFF;
    renderer_.Clear({0,0,0,1});
}

void Display::Submit(Bytes packet, const VertexLayout& layout) {
    if (packet.empty()) throw std::invalid_argument("Missing GX command");
    const auto op = packet[0];
    if ((op == 0 || op == 0x48) && packet.size() == 1) return;
    if (op == 0x08 && packet.size() == 6) return; // CP tracks VCD/VAT for each draw.
    if (op == 0x61 && packet.size() == 5) return WriteBp(GxBig32(packet.data() + 1));
    if (op == 0x10 && packet.size() >= 5) {
        const auto header = GxBig32(packet.data() + 1);
        const auto start = header & 0xFFFF, count = (header >> 16) + 1;
        if (start + count > xf_.size() || packet.size() != 5 + count * 4)
            throw std::runtime_error("Invalid GX XF write");
        for (unsigned i = 0; i < count; ++i) xf_[start + i] = GxBig32(packet.data() + 5 + i * 4);
        return;
    }
    if ((op & 0xF8) == 0x80 && packet.size() >= 3) return Draw(packet, layout);
    throw std::runtime_error(std::format("Unsupported display opcode 0x{:02X}", op));
}

void Display::WriteBp(uint32_t word) {
    const auto reg = word >> 24;
    const auto mask = reg == 0xFE ? 0xFFFFFF : bp_[0xFE];
    const auto value = bp_[reg] = (bp_[reg] & ~mask) | (word & mask);
    if (reg != 0xFE) bp_[0xFE] = 0xFFFFFF;
    if (reg >= 0xE0 && reg < 0xE8 && !(value & 0x800000)) tev_[reg - 0xE0] = value;
    if (reg == 0x47 || reg == 0x48) callbacks_.token(value & 0xFFFF, reg == 0x48);
    if (reg == 0x45 && (value & 0xFF) == 2) callbacks_.finish();
    if (reg != 0x52) return;
    const auto copy = XfbCopy::Decode(bp_, value);
    if (bp_[0x49] || copy.width != renderer_.Width() || copy.height != renderer_.Height())
        throw std::runtime_error("Display copy must cover the render target");
    auto frame = renderer_.ReadRgba8();
    callbacks_.copy(copy, frame);
    renderer_.Present();
    if (value & 0x800) {
        const auto ar = bp_[0x4F], gb = bp_[0x50];
        renderer_.Clear({(ar & 255)/255.f, ((gb >> 8)&255)/255.f, (gb & 255)/255.f, ((ar >> 8)&255)/255.f});
    }
}

void Display::Draw(Bytes packet, const VertexLayout& layout) {
    const auto count = (unsigned(packet[1]) << 8) | packet[2];
    const auto stride = layout.Stride();
    if ((count % 4) || packet.size() != 3 + count * stride)
        throw std::runtime_error("Malformed GX quads");
    // Depth-only clears have no color effect. Color draws in this subset
    // disable depth testing, so no later draw can depend on the Z buffer.
    if (!(bp_[0x41] & 8)) {
        if (bp_[0x40] != 0x1F || layout.low != 0x200 || layout.high || (layout.a & 15) != 9)
            throw std::runtime_error("Unsupported depth-only GX draw");
        return;
    }
    const auto xf = [&](unsigned i) { return std::bit_cast<float>(xf_[i]); };
    const float halfWidth = renderer_.Width() * 0.5f, halfHeight = renderer_.Height() * 0.5f;
    const unsigned left = (bp_[0x59] & 1023) * 2, top = ((bp_[0x59] >> 10) & 1023) * 2;
    if (xf(0x101A) != halfWidth || xf(0x101B) != -halfHeight ||
        xf(0x101D) != halfWidth + 342 || xf(0x101E) != halfHeight + 342 ||
        (bp_[0x20] >> 12) != left || (bp_[0x20] & 0xFFF) != top ||
        (bp_[0x21] >> 12) + 1 != left + renderer_.Width() ||
        (bp_[0x21] & 0xFFF) + 1 != top + renderer_.Height())
        throw std::runtime_error("Unsupported partial GX viewport or scissor");
    const bool color = layout.low == 0x2200;
    if ((!color && layout.low != 0x200) || layout.high != 1 || stride != (color ? 20 : 16) ||
        (layout.a & 15) != 8 || ((layout.a >> 21) & 15) != 9 ||
        (color && ((layout.a >> 14) & 7) != 5) || xf_[0x1026] != 1 ||
        (bp_[0x40] & 1) || (bp_[0x41] & 0xFE3) != 0x4A1 || bp_[0xF3] != 0x3F0000)
        throw std::runtime_error("Unsupported GX quad layout, depth, projection or blend");
    // TEV stage 0 selects register 1, or interpolates registers 0 and 1
    // with texture 0. The second stage multiplies by the rasterized color.
    const bool textured = bp_[0x28] & 0x40;
    const auto stages = 1 + ((bp_[0] >> 10) & 15);
    if (textured ? ((bp_[0x28] & 63) || bp_[0xC0] != 0x8248F || bp_[0xC1] != 0x82A70 ||
                    tev_[2] || tev_[3] || (stages == 2 && (bp_[0xC2] != 0x8F0AF || bp_[0xC3] != 0x8E2F0)) ||
                    stages > 2)
                 : (stages != 1 || bp_[0xC0] != 0x8F4AF || bp_[0xC1] != 0x8EAF0))
        throw std::runtime_error("Unsupported GX TEV combiner");
    const auto image = bp_[0x88];
    const auto w = textured ? (image & 1023) + 1 : 1;
    const auto h = textured ? ((image >> 10) & 1023) + 1 : 1;
    auto pixels = textured ? Texture(callbacks_.read, (bp_[0x94] & 0xFFFFFF) << 5, image >> 20, w, h)
                           : std::vector<uint8_t>(4, 255);
    const std::array<uint8_t,4> reg1{uint8_t(tev_[4]), uint8_t(tev_[5] >> 12),
                                     uint8_t(tev_[5]), uint8_t(tev_[4] >> 12)};
    const auto matrix = (xf_[0x1018] & 63) * 4;
    const auto texMatrix = ((xf_[0x1018] >> 6) & 63) * 4;
    const auto row = [&](unsigned i, float x, float y) { return xf(i)*x + xf(i+1)*y + xf(i+3); };
    std::array<ScreenVertex,4> vertices{};
    for (unsigned i = 0; i < count; ++i) {
        const auto* p = packet.data() + 3 + stride * i;
        const float x = Float(p), y = Float(p + 4);
        auto& v = vertices[i % 4];
        v.x = xf(0x1020)*row(matrix, x, y) + xf(0x1021);
        v.y = xf(0x1022)*row(matrix + 4, x, y) + xf(0x1023);
        const auto* uv = p + stride - 8;
        v.s = row(texMatrix, Float(uv), Float(uv + 4));
        v.t = row(texMatrix + 4, Float(uv), Float(uv + 4));
        v.rgba = reg1;
        if (!textured || stages == 2) {
            for (unsigned j = 0; j < 4; ++j) {
                const auto channel = color ? p[8+j] : (xf_[0x100C] >> (24 - j*8)) & 255;
                v.rgba[j] = (reg1[j] * channel + 127) / 255;
            }
        }
        if (i % 4 == 3) renderer_.DrawQuad(vertices, w, h, pixels);
    }
}
}
