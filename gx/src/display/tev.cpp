// SPDX-License-Identifier: GPL-3.0-only
#include "gx/display.h"
#include "gx/indirect.h"
#include <format>
#include <stdexcept>
#include <utility>

namespace key::gx {
namespace {
using Color = std::array<float,4>;
Color Register(const uint32_t* pair) {
    const auto number = [](unsigned v) { return float(int((v & 2047) ^ 1024) - 1024) / 255; };
    return {number(pair[0]), number(pair[1] >> 12), number(pair[1]), number(pair[0] >> 12)};
}

float Constant(const uint32_t* regs, unsigned selector, unsigned channel) {
    if (selector < 8) return 1.f - float(selector)/8;
    if (selector < 12) return 0;
    const auto color = Register(regs + (selector & 3)*2);
    return color[selector < 16 ? channel : (selector - 16)/4];
}

void IndirectMatrices(IndirectParameters& params, const std::array<uint32_t,256>& bp) {
    for (unsigned i=0; i<8; ++i)
        params.scales[i]=(bp[0x30+2*i]&65535) | (bp[0x31+2*i]<<16);
    for (unsigned i=0; i<3; ++i) {
        // BP stores a signed 2x3 matrix by column. The exponent is split
        // across the top two bits of all three words.
        int scale=0;
        for (unsigned j=0; j<3; ++j) {
            const auto col=bp[6+3*i+j];
            for (unsigned row=0; row<2; ++row)
                params.matrices[2*i+row][j]=int(((col>>(11*row))&2047)^1024)-1024;
            scale |= int(col>>22) << (2*j);
        }
        params.matrices[2*i][3]=params.matrices[2*i+1][3]=17-scale;
    }
}
}

bool Display::PrepareTev(GxDrawState& state, unsigned stages, unsigned generators) {
    state.tev.alphaTest = bp_[0xF3];
    const auto indirectCount = (bp_[0] >> 16) & 7;
    if (indirectCount>MaxIndirectStages)
        throw std::runtime_error("Too many GX indirect stages");
    if (stages > MaxTevStages || generators > 8)
        throw std::runtime_error(std::format("Unsupported GX pipeline: {} stages, {} generators", stages, generators));
    std::array<std::shared_ptr<GpuTexture>,8> bound{};
    const auto unit = [](unsigned map) { return (map&3) + (map>=4 ? 0x20 : 0); };
    const auto bind = [&](unsigned map) {
        if (!bound[map]) bound[map]=Texture(unit(map));
        return bound[map];
    };
    std::shared_ptr<IndirectState> indirect;
    for (unsigned i=0; i<stages; ++i) {
        const IndirectCommand cmd{bp_[0x10+i]};
        const auto source=cmd.Source();
        const bool sample=cmd.Samples(indirectCount);
        if (!sample && !cmd.Wrap() && !cmd.AddPrevious()) continue;
        if (cmd.Reserved())
            throw std::runtime_error(std::format("Invalid GX indirect stage {}: {:06X}",i,cmd.word));
        if (!indirect) {
            indirect=std::make_shared<IndirectState>();
            IndirectMatrices(indirect->params,bp_);
        }
        if (!sample || indirect->images[source]) continue;
        const auto order=bp_[0x27]>>(6*source), map=order&7, coord=(order>>3)&7;
        const auto scale=(bp_[0x25+source/2]>>(8*(source%2)))&255;
        const auto image=bp_[0x88+unit(map)];
        indirect->images[source]=bind(map);
        indirect->modes[source]=bp_[0x80+unit(map)];
        indirect->params.sources[source]={coord<generators ? coord : 0,scale,
                                          (image&1023)+1,((image>>10)&1023)+1};
    }
    state.tev.swapTables = 0;
    for (unsigned i=0; i<4; ++i) {
        state.tev.registers[i] = Register(tev_.data()+2*i);
        // KSEL pairs share their low nibbles with the RG and BA selectors.
        const auto rg = bp_[0xF6+2*i] & 15, ba = bp_[0xF7+2*i] & 15;
        state.tev.swapTables |= (rg | (ba << 4)) << (8*i);
    }
    bool needsColor1 = false;
    for (unsigned i=0; i<stages; ++i) {
        const auto c = bp_[0xC0 + 2*i], a = bp_[0xC1 + 2*i];
        // Bias 3 changes the meaning of the subtract and scale fields.
        if ((c & 0x30000)==0x30000 || (a & 0x30000)==0x30000)
            throw std::runtime_error(std::format("Unsupported TEV comparison stage {} {:06X}/{:06X}",i,c,a));
        const auto order = (bp_[0x28+i/2] >> (12*(i%2))) & 0xFFF;
        const auto map = order & 7, coord = (order >> 3) & 7;
        if (order & 64) {
            state.images[i] = bind(map);
            state.modes[i] = bp_[0x80+unit(map)];
        }
        if (indirect) {
            const auto image=bp_[0x88+unit(map)];
            indirect->params.stages[i]={bp_[0x10+i],0,
                                        (image&1023)+1,((image>>10)&1023)+1};
        }
        // Raster selection is independent of the texture enable bit.
        const auto raster = (order >> 7) & 7;
        needsColor1 |= raster == 1;
        state.tev.stages[i] = {c, a, indirect && coord>=generators ? 0 : coord, raster + 1};
        const auto selects = bp_[0xF6+i/2] >> (4+10*(i%2));
        for (unsigned j=0; j<4; ++j)
            state.tev.constants[i][j] = Constant(tev_.data()+8, (selects >> (j==3 ? 5 : 0)) & 31,j);
    }
    state.indirect=std::move(indirect);
    return needsColor1;
}
}
