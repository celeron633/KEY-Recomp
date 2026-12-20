// SPDX-License-Identifier: GPL-3.0-only
#include "gx/display.h"
#include "gx/texture.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <stdexcept>
#include <utility>

namespace key::gx {
namespace {
using Bytes = std::span<const uint8_t>;
using Color = std::array<float,4>;
unsigned Word(const uint8_t* p) { return (unsigned(p[0])<<8) | p[1]; }

unsigned TextureMatrix(uint32_t low, uint32_t high, unsigned index) {
    return (index < 4 ? low >> (6+index*6) : high >> ((index-4)*6)) & 63;
}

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

unsigned ScalarSize(unsigned type) {
    if (type > 4) throw std::runtime_error("Invalid GX component format");
    return 1u << (type/2);
}

float Component(const uint8_t* p, unsigned type, unsigned shift) {
    if (type == 4) return std::bit_cast<float>(GxBig32(p));
    int value = type == 0 ? int(p[0]) : type == 1 ? int(int8_t(p[0])) :
                type == 2 ? int(Word(p)) : int(int16_t(Word(p)));
    // GX fixed-point shifts are 0..31. The scale is an exact normal float.
    return float(value) * std::bit_cast<float>((127u - shift) << 23);
}

using Vec3 = std::array<float,3>;
float Dot(Vec3 a, Vec3 b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }

Vec3 Unit(Vec3 v) {
    const float length = std::sqrt(Dot(v,v));
    if (length > 0) for (auto& x : v) x /= length;
    return v;
}

// XF lights have 16 words each. Positions and transformed normals are in
// eye space, before projection. RGB and alpha use separate channel controls.
float LightWeight(const uint32_t* light, uint32_t control, Vec3 position, Vec3 normal) {
    const auto value = [&](unsigned i) { return std::bit_cast<float>(light[i]); };
    Vec3 delta{value(10)-position[0], value(11)-position[1], value(12)-position[2]};
    const float distance2 = Dot(delta,delta);
    const float distance = std::sqrt(distance2);
    Vec3 direction = normal;
    if (distance > 0) for (unsigned i=0; i<3; ++i) direction[i] = delta[i]/distance;
    float weight = 1;
    const auto attenuation = (control >> 9) & 3;
    if (attenuation == 3) {
        const float cosine = std::max(0.f, Dot(direction, {value(13),value(14),value(15)}));
        const float angle = value(4) + cosine*value(5) + cosine*cosine*value(6);
        const float divisor = value(7) + distance*value(8) + distance2*value(9);
        weight = divisor > 0 ? std::max(0.f,angle)/divisor : 0;
    } else if (attenuation == 1) {
        throw std::runtime_error("Unsupported XF specular attenuation");
    }
    switch ((control >> 7) & 3) {
    case 0: return weight;
    case 1: return weight * Dot(direction,normal);
    case 2: return weight * std::max(0.f,Dot(direction,normal));
    default: throw std::runtime_error("Invalid XF diffuse function");
    }
}

void Shade(std::array<uint8_t,4>& rgba, const uint32_t* xf, const uint8_t* color,
           unsigned matrix, Vec3 position, Vec3 normal) {
    const auto mask = [](uint32_t control) {
        return (control & 2) ? ((control >> 2) & 15) | ((control >> 7) & 0xF0) : 0u;
    };
    if (mask(xf[0x100E]) || mask(xf[0x1010])) {
        const unsigned base = 0x400 + 3*((matrix/4)&31);
        Vec3 transformed;
        for (unsigned j=0; j<3; ++j)
            transformed[j] = Dot(normal, {std::bit_cast<float>(xf[base+3*j]),
                std::bit_cast<float>(xf[base+3*j+1]),std::bit_cast<float>(xf[base+3*j+2])});
        normal = Unit(transformed);
    }
    for (unsigned first : {0u,3u}) {
        const auto control = xf[first ? 0x1010 : 0x100E];
        const unsigned end = first ? 4 : 3;
        std::array<float,4> lighting{};
        for (unsigned j=first; j<end; ++j) {
            const auto component = [&](unsigned reg, unsigned bit) -> uint8_t {
                if (color && (control & bit)) return color[j];
                return uint8_t(xf[reg] >> (24-8*j));
            };
            rgba[j] = component(0x100C,1);
            lighting[j] = component(0x100A,64);
        }
        if (!(control & 2)) continue;
        for (unsigned bits=mask(control); bits; bits &= bits-1) {
            const auto* light = xf + 0x600 + 16*std::countr_zero(bits);
            const auto weight = LightWeight(light,control,position,normal);
            for (unsigned j=first; j<end; ++j)
                lighting[j] += std::round(weight * uint8_t(light[3] >> (24-8*j)));
        }
        for (unsigned j=first; j<end; ++j) {
            if (!std::isfinite(lighting[j])) throw std::runtime_error("Invalid XF lighting result");
            const int intensity = int(std::clamp(lighting[j],0.f,255.f));
            rgba[j] = (rgba[j] * (intensity + (intensity >> 7))) >> 8;
        }
    }
}
}

Bytes Display::Array(unsigned slot, unsigned index, unsigned size) const {
    const auto base = cp_[0xA0+slot] & 0x1FFFFFFF;
    const auto offset = index * (cp_[0xB0+slot] & 255);
    auto data = callbacks_.read(base + offset, size);
    if (data.size() != size)
        throw std::runtime_error(std::format("GX array {} index {} outside RAM",slot,index));
    return data;
}

std::shared_ptr<GpuTexture> Display::Texture(unsigned slot) {
    const auto image = bp_[0x88+slot], address = bp_[0x94+slot] << 5;
    const auto desc = TextureImage::Decode(image);
    if (const auto pending = pendingTexture_.lock()) {
        const auto& copy = pending->copy;
        if (address == copy.address && desc.format == copy.format &&
            desc.width == copy.width && desc.height == copy.height)
            return pending->image;
    }
    const auto source = callbacks_.read(address, desc.bytes);
    if (source.size() != desc.bytes) throw std::runtime_error("GX texture outside RAM");
    Bytes colors;
    uint32_t tlut = 0;
    if (desc.format == 8 || desc.format == 9) {
        tlut = bp_[0x98+slot];
        const auto offset = (tlut & 1023) * 512;
        const auto size = desc.format == 8 ? 32u : 512u;
        if (offset + size > palette_.size() ||
            std::find(valid_.begin()+offset/32,valid_.begin()+(offset+size)/32,0) != valid_.begin()+(offset+size)/32)
            throw std::runtime_error("Unloaded GX palette");
        colors = Bytes(palette_).subspan(offset, size);
    }
    // Keep hot textures across scene transitions. Recency only decides
    // eviction, never whether mutable guest data can be reused.
    auto [it, inserted] = images_.try_emplace(address);
    auto& item = it->second;
    if (inserted) {
        recentImages_.push_front(address);
        item.recency = recentImages_.begin();
    } else {
        recentImages_.splice(recentImages_.begin(), recentImages_, item.recency);
    }
    if (item.texture && image == item.image && item.palette == tlut &&
        std::ranges::equal(source, item.source) && std::ranges::equal(colors,item.colors))
        return item.texture;
    const auto pixels = desc.Rgba(source, colors, (tlut >> 10) & 3);
    auto texture = renderer_.Upload(desc.width, desc.height, pixels);
    cachedBytes_ -= item.bytes;
    item.image = image;
    item.palette = tlut;
    item.texture = texture;
    item.source.assign(source.begin(), source.end());
    item.colors.assign(colors.begin(), colors.end());
    item.bytes = pixels.size() + source.size() + colors.size();
    cachedBytes_ += item.bytes;
    // One GX image is at most 1024x1024 and always fits on its own.
    while (images_.size() > 2048 || cachedBytes_ > 128 * 1024 * 1024) {
        const auto victim = images_.find(recentImages_.back());
        cachedBytes_ -= victim->second.bytes;
        images_.erase(victim);
        recentImages_.pop_back();
    }
    return texture;
}

Display::Display(D3D11Renderer& renderer, Callbacks callbacks)
    : renderer_(renderer), callbacks_(std::move(callbacks)) {
    bp_[0xFE] = 0xFFFFFF;
    renderer_.Clear({0,0,0,1});
}

std::string Display::DescribeState() const {
    const auto generators = bp_[0] & 15;
    const auto stages = 1 + ((bp_[0] >> 10) & 15);
    std::string out = std::format(
        "BP genmode={:06X} depth={:06X} blend={:06X} alpha_test={:06X} pixel_format={:06X} copy={:06X}\n"
        "CP vcd={:08X}/{:08X} XF projection={:08X} matrix_index={:08X}/{:08X} dual={} texgens={} stages={}\n",
        bp_[0], bp_[0x40], bp_[0x41], bp_[0xF3], bp_[0x43], bp_[0x52],
        cp_[0x50], cp_[0x60], xf_[0x1026], xf_[0x1018], xf_[0x1019], xf_[0x1012], generators, stages);
    // Report raw copy parameters even if decoding the target format failed.
    out += std::format("EFB copy target={} origin=({},{}) source={}x{} address=0x{:08X} stride={} half_scale={}\n",
        bp_[0x52] & 0x4000 ? "XFB" : "texture", bp_[0x49] & 1023, (bp_[0x49] >> 10) & 1023,
        (bp_[0x4A] & 1023) + 1, ((bp_[0x4A] >> 10) & 1023) + 1, bp_[0x4B] << 5,
        (bp_[0x4D] & 1023) * 32, (bp_[0x52] >> 9) & 1);
    for (unsigned i = 0; i < std::min(generators, 8u); ++i) {
        const auto gen = xf_[0x1040+i];
        const auto matrix = TextureMatrix(xf_[0x1018],xf_[0x1019],i);
        out += std::format("texgen[{}] XF[0x{:04X}]=0x{:08X} type={} source={} matrix={} post=0x{:08X}\n",
            i, 0x1040+i, gen, (gen>>4)&7, (gen>>7)&31, matrix, xf_[0x1050+i]);
        for (unsigned k = 0; k < 3; ++k) {
            const auto base = (matrix+k)*4;
            out += std::format("  row[{}]={:08X} {:08X} {:08X} {:08X}", k, xf_[base], xf_[base+1],
                               xf_[base+2], xf_[base+3]);
            if (xf_[0x1012]) {
                const auto post = 0x500 + ((xf_[0x1050+i]+k)&63)*4;
                out += std::format(" post={:08X} {:08X} {:08X} {:08X}", xf_[post], xf_[post+1],
                                   xf_[post+2], xf_[post+3]);
            }
            out += '\n';
        }
    }
    for (unsigned i = 0; i < stages; ++i) {
        const auto order = (bp_[0x28+i/2] >> (12*(i%2))) & 0xFFF;
        out += std::format("tev[{}] color={:06X} alpha={:06X} order={:03X}", i, bp_[0xC0+2*i], bp_[0xC1+2*i], order);
        if (order & 64) {
            const auto unit = (order & 3) + (order & 4 ? 0x20 : 0);
            out += std::format(" map={} coord={} image={:06X} address=0x{:08X} mode={:06X}",
                               order&7, (order>>3)&7, bp_[0x88+unit], bp_[0x94+unit]<<5, bp_[0x80+unit]);
        }
        out += '\n';
    }
    return out;
}

void Display::Submit(Bytes packet, const VertexLayout& layout) {
    if (packet.empty()) throw std::invalid_argument("Missing GX command");
    const auto op = packet[0];
    if ((op == 0 || op == 0x48) && packet.size() == 1) return;
    if (op == 0x08 && packet.size() == 6) {
        cp_[packet[1]] = GxBig32(packet.data()+2);
        return;
    }
    if (op >= 0x20 && op <= 0x38 && !(op & 7) && packet.size() == 5) {
        const auto header = Word(packet.data()+3);
        const auto start = header & 0xFFF, count = 1 + (header >> 12);
        if (start + count > 0x1000) throw std::runtime_error("Invalid indexed XF destination");
        auto data = Array(12+(op-0x20)/8,Word(packet.data()+1),count*4);
        for (unsigned i=0; i<count; ++i) xf_[start+i] = GxBig32(data.data()+i*4);
        return;
    }
    if (op == 0x61 && packet.size() == 5) return WriteBp(GxBig32(packet.data() + 1));
    if (op == 0x10 && packet.size() >= 5) {
        const auto header = GxBig32(packet.data() + 1);
        const auto start = header & 0xFFFF, count = (header >> 16) + 1;
        if (start + count > xf_.size() || packet.size() != 5 + count * 4)
            throw std::runtime_error("Invalid GX XF write");
        for (unsigned i = 0; i < count; ++i) xf_[start + i] = GxBig32(packet.data() + 5 + i * 4);
        return;
    }
    const auto primitive = op & 0xF8;
    if ((primitive == 0x80 || primitive == 0x90 || primitive == 0x98 || primitive == 0xA0) &&
        packet.size() >= 3) return Draw(packet, layout);
    throw std::runtime_error(std::format("Unsupported display opcode 0x{:02X}", op));
}

void Display::WriteBp(uint32_t word) {
    const auto reg = word >> 24;
    const auto mask = reg == 0xFE ? 0xFFFFFF : bp_[0xFE];
    const auto value = bp_[reg] = (bp_[reg] & ~mask) | (word & mask);
    if (reg != 0xFE) bp_[0xFE] = 0xFFFFFF;
    if (reg >= 0xE0 && reg < 0xE8) tev_[reg - 0xE0 + (value >> 23)*8] = value;
    if (reg == 0x65) {
        const auto offset = (value & 1023) * 512, size = ((value>>10)&2047)*32;
        if (!size || offset + size > 0x80000) throw std::runtime_error("Invalid GX palette load");
        const auto data = callbacks_.read(bp_[0x64] << 5, size);
        if (data.size() != size) throw std::runtime_error("GX palette exceeds RAM");
        palette_.resize(0x80000);
        valid_.resize(0x80000/32);
        std::ranges::copy(data,palette_.begin()+offset);
        std::fill_n(valid_.begin()+offset/32,size/32,1);
    }
    if (reg == 0x47 || reg == 0x48) callbacks_.token(value & 0xFFFF, reg == 0x48);
    if (reg == 0x45 && (value & 0xFF) == 2) callbacks_.finish();
    if (reg == 0x52) CopyEfb(value);
}

std::vector<uint8_t> Display::TakeLastFrame() {
    if (lastSnapshot_) {
        auto frame = D3D11Renderer::ReadSnapshot(*lastSnapshot_);
        lastSnapshot_.reset();
        return frame;
    }
    return std::move(lastFrame_);
}

void Display::CopyEfb(uint32_t control) {
    const auto width = renderer_.Width(), height = renderer_.Height();
    // Only the most recent texture copy is eligible for direct sampling.
    // A subsequent copy can overlap any part of the old image.
    pendingTexture_.reset();
    if (control & 0x4000) {
        const auto copy = XfbCopy::Decode(bp_, control);
        if (bp_[0x49] || copy.width != width || copy.height != height)
            throw std::runtime_error("Display copy must cover the render target");
        auto snapshot = callbacks_.defer ? renderer_.Snapshot(false, false) : nullptr;
        if (snapshot && callbacks_.defer(copy.address, copy.bytes, true, [copy,snapshot](auto dst) {
                auto pixels = EncodeLinearXfb(copy, D3D11Renderer::ReadSnapshot(*snapshot));
                std::ranges::copy(pixels, dst.begin());
            })) {
            callbacks_.copy(copy, {});
            renderer_.Present();
            lastSnapshot_ = std::move(snapshot);
            lastFrame_.clear();
        } else {
            auto frame = renderer_.ReadRgba8();
            callbacks_.copy(copy, frame);
            renderer_.Present();
            lastSnapshot_.reset();
            lastFrame_ = std::move(frame);
        }
    } else {
        const auto pixelFormat = bp_[0x43] & 7;
        const auto copy = TextureCopy::Decode(bp_, control, pixelFormat == 3);
        if ((copy.format != 4 && copy.format != 6) || pixelFormat > 1)
            throw std::runtime_error(std::format("Unsupported GX texture copy: EFB {} format 0x{:X} control 0x{:X}",
                                                 pixelFormat, copy.format, control));
        bool deferred = false;
        if (callbacks_.defer && copy.format == 6 && pixelFormat == 0 && !copy.x && !copy.y &&
            copy.sourceWidth == width && copy.sourceHeight == height && !((width | height) & 1) &&
            copy.stride == copy.rowBytes) {
            auto pending = std::make_shared<PendingTexture>(copy, renderer_.Snapshot(copy.width != width, true));
            deferred = callbacks_.defer(copy.address, copy.bytes, false, [pending](auto dst) {
                auto packed = pending->copy;
                // The GPU has already averaged and forced alpha to 255.
                packed.sourceWidth = packed.width;
                packed.sourceHeight = packed.height;
                packed.WriteColor(D3D11Renderer::ReadSnapshot(*pending->image),
                                  packed.width, packed.height, true, dst);
            });
            if (deferred) pendingTexture_ = pending;
        }
        if (!deferred) {
            if (!callbacks_.textureDestination) throw std::runtime_error("No GX texture destination");
            auto dst = callbacks_.textureDestination(copy.address, copy.bytes);
            if (dst.size() != copy.bytes) throw std::runtime_error("GX texture copy outside RAM");
            copy.WriteColor(renderer_.ReadRgba8(), width, height, pixelFormat == 1, dst);
        }
    }
    if (control & 0x800) {
        const auto ar = bp_[0x4F], gb = bp_[0x50];
        renderer_.Clear({(ar & 255)/255.f, ((gb >> 8)&255)/255.f, (gb & 255)/255.f, ((ar >> 8)&255)/255.f});
    }
}

void Display::Draw(Bytes packet, const VertexLayout& layout) {
    const auto count = Word(packet.data()+1), stride = layout.Stride();
    const auto primitive = packet[0] & 0xF8;
    if (packet.size() != 3 + count * stride || (primitive == 0x80 && count%4) ||
        (primitive == 0x90 && count%3))
        throw std::runtime_error("Malformed GX vertex packet");
    // BP GENMODE culls triangles by winding, including both sides of a strip.
    // Consume the packet but avoid any draw or attachment writes for CullAll.
    const auto cull = CullMode((bp_[0] >> 14) & 3);
    if (count < 3 || cull == CullMode::All) return;
    const auto xf = [&](unsigned i) { return std::bit_cast<float>(xf_[i]); };
    const float halfWidth = renderer_.Width() * 0.5f, halfHeight = renderer_.Height() * 0.5f;
    const unsigned left = (bp_[0x59] & 1023) * 2, top = ((bp_[0x59] >> 10) & 1023) * 2;
    if (xf(0x101A) != halfWidth || xf(0x101B) != -halfHeight ||
        xf(0x101D) != halfWidth + 342 || xf(0x101E) != halfHeight + 342 ||
        (bp_[0x20] >> 12) != left || (bp_[0x20] & 0xFFF) != top ||
        (bp_[0x21] >> 12) + 1 != left + renderer_.Width() ||
        (bp_[0x21] & 0xFFF) + 1 != top + renderer_.Height())
        throw std::runtime_error("Unsupported partial GX viewport or scissor");
    if (xf_[0x1026] != 1)
        throw std::runtime_error(std::format("Unsupported GX projection XF 0x1026=0x{:X}", xf_[0x1026]));
    if (bp_[0x41] & 0x802)
        throw std::runtime_error(std::format("Unsupported GX blend or logic operation BP 0x41=0x{:06X}", bp_[0x41]));
    GxDrawState state{};
    state.cull = cull;
    state.tev.alphaTest = bp_[0xF3];
    state.blend = bp_[0x41];
    state.depth = bp_[0x40];
    const auto stages = 1 + ((bp_[0] >> 10) & 15);
    const auto generators = bp_[0] & 15;
    if (stages > MaxTevStages || generators > 8)
        throw std::runtime_error(std::format("Unsupported GX pipeline: {} stages, {} generators", stages, generators));
    std::array<std::shared_ptr<GpuTexture>,8> bound{};
    for (unsigned i=0; i<4; ++i) state.tev.registers[i] = Register(tev_.data()+2*i);
    for (unsigned i=0; i<stages; ++i) {
        const auto c = bp_[0xC0 + 2*i], a = bp_[0xC1 + 2*i];
        if (((c | a) & 0x070000) || (a & 15))
            throw std::runtime_error(std::format("Unsupported TEV arithmetic {:06X}/{:06X}",c,a));
        const auto order = (bp_[0x28+i/2] >> (12*(i%2))) & 0xFFF;
        const auto map = order & 7, coord = (order >> 3) & 7;
        if (order & 64) {
            const auto unit = (map & 3) + (map >= 4 ? 0x20 : 0);
            if (!bound[map]) bound[map] = Texture(unit);
            state.images[i] = bound[map];
            state.modes[i] = bp_[0x80+unit];
        }
        state.tev.stages[i] = {c, a, coord, 1};
        const auto selects = bp_[0xF6+i/2] >> (4+10*(i%2));
        for (unsigned j=0; j<4; ++j)
            state.tev.constants[i][j] = Constant(tev_.data()+8, (selects >> (j==3 ? 5 : 0)) & 31,j);
    }
    if ((layout.low & 0x181FE) || (layout.high & ~0xFFFFu) || !(layout.low & 0x600))
        throw std::runtime_error("Unsupported GX vertex descriptor");
    const auto row = [&](unsigned i, float x, float y, float z) {
        return xf(i)*x + xf(i+1)*y + xf(i+2)*z + xf(i+3);
    };
    auto& vertices = vertexBuffer_;
    vertices.clear();
    vertices.reserve(primitive == 0x90 ? count : count * 3);
    std::array<Bytes,12> arrays{};
    // In a direct triangle list, equal records under the same XF state
    // produce equal vertices. Adjacent faces often share the last edge.
    const bool directTriangles = primitive == 0x90 && !(layout.low & 0x5400) && !(layout.high & 0xAAAA);
    const auto* p = packet.data() + 3;
    ScreenVertex first{}, prev{}, before{};
    for (unsigned i=0; i<count; ++i) {
        const auto end = p + stride;
        if (directTriangles && i >= 2 && !std::memcmp(p, p - 2*stride, stride)) {
            vertices.push_back(vertices[i-2]);
            p = end;
            continue;
        }
        const auto matrix = ((layout.low & 1 ? *p++ : xf_[0x1018]) & 63) * 4;
        auto field = [&](unsigned slot, unsigned mode, unsigned size) -> const uint8_t* {
            if (mode == 1) { auto* data = p; p += size; return data; }
            const auto index = mode == 2 ? unsigned(*p) : Word(p);
            p += mode == 2 ? 1 : 2;
            // Attribute modes are fixed for this packet. Borrow each array
            // once and check the complete component range for every index.
            auto& view = arrays[slot];
            if (!i && callbacks_.arrayView)
                view = callbacks_.arrayView(cp_[0xA0+slot] & 0x1FFFFFFF);
            const auto offset = index * (cp_[0xB0+slot] & 255);
            if (offset + size <= view.size()) return view.data() + offset;
            return Array(slot,index,size).data();
        };
        auto vector = [&](unsigned slot, unsigned mode, unsigned fmt, unsigned n) {
            const auto type = (fmt >> 1) & 7, size = ScalarSize(type);
            const auto shift = type < 2 && !(layout.a & (1u<<30)) ? 0u : (fmt>>4) & 31;
            const auto* data = field(slot,mode,size*n);
            std::array<float,3> v{};
            for (unsigned j=0;j<n;++j) v[j] = Component(data+j*size,type,shift);
            return v;
        };
        const auto xyz = vector(0,(layout.low >> 9)&3,layout.a,2+(layout.a&1));
        ScreenVertex v{};
        const Vec3 position{row(matrix,xyz[0],xyz[1],xyz[2]), row(matrix+4,xyz[0],xyz[1],xyz[2]),
                            row(matrix+8,xyz[0],xyz[1],xyz[2])};
        v.x = xf(0x1020)*position[0] + xf(0x1021);
        v.y = xf(0x1022)*position[1] + xf(0x1023);
        v.z = std::clamp(1 + xf(0x1024)*position[2] + xf(0x1025),0.f,1.f);
        std::array<float,3> normal{};
        if (const auto mode = (layout.low >> 11)&3) {
            if (layout.a & 0x200) throw std::runtime_error("Unsupported GX NBT normals");
            const auto type = (layout.a>>10)&7, size = ScalarSize(type);
            const auto* data = field(1,mode,3*size);
            for (unsigned j=0; j<3; ++j)
                normal[j] = Component(data+j*size,type,size == 1 ? 6 : 14);
        }
        const auto colorMode = (layout.low >> 13)&3;
        if (colorMode && ((layout.a>>14)&7) != 5) throw std::runtime_error("Expected RGBA8 vertex color");
        const auto* color = colorMode ? field(2,colorMode,4) : nullptr;
        Shade(v.rgba,xf_.data(),color,matrix,position,normal);
        // TEX4 crosses the VAT B/C boundary. All coordinates have a
        // count bit, a three-bit component format and a five-bit shift.
        const uint32_t formats[]{layout.a>>21, layout.b, layout.b>>9, layout.b>>18,
            (layout.b>>27 & 15) | (layout.c<<4), layout.c>>5, layout.c>>14, layout.c>>23};
        std::array<std::array<float,3>,8> uv{};
        for (unsigned j=0; j<8; ++j) {
            const auto mode = (layout.high >> (2*j)) & 3;
            if (mode) uv[j] = vector(4+j,mode,formats[j],1+(formats[j]&1));
        }
        if (p != end) throw std::runtime_error("GX vertex stride mismatch");
        std::array<Vec3,8> generated{};
        for (unsigned j=0; j<generators; ++j) {
            const auto generator = xf_[0x1040+j];
            const unsigned type = (generator >> 4) & 7;
            const unsigned source = (generator >> 7) & 31;
            if (type != 0 || (source > 1 && (source < 5 || source > 12)))
                throw std::runtime_error(std::format(
                    "Unsupported GX texgen[{}] XF[0x{:04X}]=0x{:08X} type={} source={}",
                    j, 0x1040+j, generator, type, source));
            // Geometry texgen uses the original position, not the vertex
            // transformed for the screen. The selected XF matrix applies once.
            const auto& coords = source == 0 ? xyz : source == 1 ? normal : uv[source-5];
            const auto base = TextureMatrix(xf_[0x1018],xf_[0x1019],j)*4;
            const float z = (generator & 4) ? coords[2] : 1;
            float s = row(base,coords[0],coords[1],z), t = row(base+4,coords[0],coords[1],z);
            float q = (generator & 2) ? row(base+8,coords[0],coords[1],z) : 1;
            if (xf_[0x1012]) {
                const auto post = xf_[0x1050+j];
                Vec3 input{s,t,q};
                if (post & 0x100) input = Unit(input);
                for (unsigned k=0; k<3; ++k)
                    generated[j][k] = row(0x500 + ((post+k)&63)*4, input[0], input[1], input[2]);
            } else {
                generated[j] = {s,t,q};
            }
            if (!generated[j][2]) {
                for (unsigned k=0; k<2; ++k)
                    generated[j][k] = std::clamp(generated[j][k]*0.5f,-1.f,1.f);
            }
        }
        for (unsigned j=0; j<stages; ++j) v.stq[j] = generated[state.tev.stages[j][2]];
        if (primitive == 0x90) {
            vertices.push_back(v);
            continue;
        }
        if (primitive == 0x80) {
            if (i%4 == 0) first = v;
            if (i%4 >= 2) vertices.insert(vertices.end(), {first,prev,v});
        } else if (primitive == 0xA0) {
            if (i == 0) first = v;
            if (i >= 2) vertices.insert(vertices.end(), {first,prev,v});
        } else if (i >= 2) {
            if (i & 1) vertices.insert(vertices.end(), {prev,before,v});
            else vertices.insert(vertices.end(), {before,prev,v});
        }
        before = prev;
        prev = v;
    }
    renderer_.DrawTriangles(vertices,state);
}
}
