// SPDX-License-Identifier: GPL-3.0-only
#include "gx/display.h"
#include "fields.h"
#include "../profile_timer.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <format>
#include <stdexcept>

namespace key::gx {
namespace {
using Bytes = std::span<const uint8_t>;
unsigned ScalarSize(unsigned type) {
    if (type > 4) throw std::runtime_error("Invalid GX component format");
    return 1u << (type/2);
}

float Component(const uint8_t* p, unsigned type, unsigned shift) {
    if (type == 4) return std::bit_cast<float>(GxBig32(p));
    int value = type == 0 ? int(p[0]) : type == 1 ? int(int8_t(p[0])) :
                type == 2 ? int(detail::Word(p)) : int(int16_t(detail::Word(p)));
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
           unsigned matrix, Vec3 position, Vec3 normal, unsigned channel) {
    const auto mask = [](uint32_t control) {
        return (control & 2) ? ((control >> 2) & 15) | ((control >> 7) & 0xF0) : 0u;
    };
    if (mask(xf[0x100E + channel]) || mask(xf[0x1010 + channel])) {
        const unsigned base = 0x400 + 3*((matrix/4)&31);
        Vec3 transformed;
        for (unsigned j=0; j<3; ++j)
            transformed[j] = Dot(normal, {std::bit_cast<float>(xf[base+3*j]),
                std::bit_cast<float>(xf[base+3*j+1]),std::bit_cast<float>(xf[base+3*j+2])});
        normal = Unit(transformed);
    }
    for (unsigned first : {0u,3u}) {
        const auto control = xf[(first ? 0x1010 : 0x100E) + channel];
        const unsigned end = first ? 4 : 3;
        std::array<float,4> lighting{};
        for (unsigned j=first; j<end; ++j) {
            const auto component = [&](unsigned reg, unsigned bit) -> uint8_t {
                if (color && (control & bit)) return color[j];
                return uint8_t(xf[reg] >> (24-8*j));
            };
            rgba[j] = component(0x100C + channel,1);
            lighting[j] = component(0x100A + channel,64);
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

// GX widens a segment along its minor screen axis. Keeping the endpoint
// attributes at both corners preserves color, depth and projective STQ.
void Expand(std::vector<ScreenVertex>& out, const ScreenVertex& a, const ScreenVertex& b,
            bool point, float dx, float dy, const std::array<float,8>& offsets) {
    if (!point) {
        if (a.x==b.x && a.y==b.y) return;
        if (std::abs(b.y-a.y)*dx > std::abs(b.x-a.x)*dy) dy=0;
        else dx=0;
    }
    ScreenVertex tl=a, tr=a, bl=b, br=b;
    tl.x-=dx; tl.y+=dy;
    br.x+=dx; br.y-=dy;
    tr.x+=dx; tr.y+=point ? dy : -dy;
    bl.x-=dx; bl.y+=point ? -dy : dy;
    for (unsigned i=0; i<offsets.size(); ++i) {
        tr.stq[i][0]+=offsets[i];
        br.stq[i][0]+=offsets[i];
        if (point) {
            bl.stq[i][1]+=offsets[i];
            br.stq[i][1]+=offsets[i];
        }
    }
    out.insert(out.end(),{tl,tr,bl, bl,tr,br});
}

}

void Display::Draw(Bytes packet, const VertexLayout& layout) {
    auto* profile = renderer_.Profile();
    detail::ProfileTimer timer(profile, &DrawProfile::state);
    const auto count = detail::Word(packet.data()+1), stride = layout.Stride();
    const auto primitive = packet[0] & 0xF8;
    if (packet.size() != 3 + count * stride || (primitive == 0x80 && count%4) ||
        (primitive == 0x90 && count%3) || (primitive == 0xA8 && count%2))
        throw std::runtime_error("Malformed GX vertex packet");
    // BP GENMODE culls triangles by winding, including both sides of a strip.
    // Consume the packet but avoid any draw or attachment writes for CullAll.
    const bool point = primitive==0xB8, expand = primitive>=0xA8;
    const auto cull = expand ? CullMode::None : CullMode((bp_[0] >> 14) & 3);
    if (count < (point ? 1u : expand ? 2u : 3u) || cull == CullMode::All) return;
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
    state.blend = bp_[0x41];
    state.depth = bp_[0x40];
    const auto stages = 1 + ((bp_[0] >> 10) & 15);
    const auto generators = bp_[0] & 15;
    if (profile) ++profile->preparations;
    const bool needsColor1 = PrepareTev(state,stages,generators);
    if (!SupportsDescriptor(layout))
        throw std::runtime_error("Unsupported GX vertex descriptor");
    const auto textureMatrices = layout.TextureMatrixMask();
    const auto matrixBytes = std::popcount(textureMatrices);
    const auto row = [&](unsigned i, float x, float y, float z) {
        return xf(i)*x + xf(i+1)*y + xf(i+2)*z + xf(i+3);
    };
    timer.Next(&DrawProfile::vertices);
    auto& vertices = vertexBuffer_;
    vertices.clear();
    vertices.reserve(expand ? count*6 : primitive==0x80 ? count/4*6 : count);
    std::array<float,8> offsets{};
    float dx=0, dy=0;
    if (expand) {
        const auto size=bp_[0x22];
        const float pixels=float((size >> (point ? 8 : 0)) & 255)/6;
        dx=pixels/renderer_.Width();
        dy=pixels/renderer_.Height();
        constexpr float offset[]{0,1.f/16,1.f/8,1.f/4,1.f/2,1,1,1};
        const auto amount=offset[(size >> (point ? 19 : 16))&7];
        for (unsigned j=0; j<(state.indirect ? generators : stages); ++j) {
            const auto coord=state.indirect ? j : state.tev.stages[j][2];
            if (bp_[0x30+coord*2] & (point ? 0x80000 : 0x40000)) offsets[j]=amount;
        }
    }
    std::array<Bytes,12> arrays{};
    // In a direct triangle list, equal records under the same XF state
    // produce equal vertices. Adjacent faces often share the last edge.
    const bool directTriangles = primitive == 0x90 && !(layout.low & 0x5400) && !(layout.high & 0xAAAA);
    const auto* p = packet.data() + 3;
    ScreenVertex first{}, prev{};
    for (unsigned i=0; i<count; ++i) {
        const auto end = p + stride;
        if (directTriangles && i >= 2 && !std::memcmp(p, p - 2*stride, stride)) {
            vertices.push_back(vertices[i-2]);
            p = end;
            continue;
        }
        const auto matrix = ((layout.low & 1 ? *p++ : xf_[0x1018]) & 63) * 4;
        // Matrix bytes precede all vertex attributes, even for inactive
        // generators. Enabled indices are packed in ascending texgen order.
        const auto* indices = p;
        p += matrixBytes;
        auto field = [&](unsigned slot, unsigned mode, unsigned size) -> const uint8_t* {
            if (mode == 1) { auto* data = p; p += size; return data; }
            const auto index = mode == 2 ? unsigned(*p) : detail::Word(p);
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
        Shade(v.rgba,xf_.data(),color,matrix,position,normal,0);
        if (needsColor1) Shade(v.rgba1,xf_.data(),nullptr,matrix,position,normal,1);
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
            const auto index = (textureMatrices & (1u<<j)) ? (*indices++ & 63u)
                : detail::TextureMatrix(xf_[0x1018],xf_[0x1019],j);
            const auto base = index*4;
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
        if (state.indirect) v.stq=generated;
        else for (unsigned j=0; j<stages; ++j) v.stq[j] = generated[state.tev.stages[j][2]];
        if (expand) {
            if (point || (primitive==0xB0 ? i!=0 : (i&1)!=0))
                Expand(vertices,point ? v : prev,v,point,dx,dy,offsets);
            prev=v;
            continue;
        }
        if (primitive == 0x80) {
            if (i%4 == 0) first = v;
            if (i%4 >= 2) vertices.insert(vertices.end(), {first,prev,v});
            prev = v;
        } else {
            vertices.push_back(v);
        }
    }
    timer.Next(nullptr);
    const auto topology = primitive == 0x98 ? TriangleTopology::Strip :
                          primitive == 0xA0 ? TriangleTopology::Fan : TriangleTopology::List;
    if (profile) {
        auto& counts = profile->layouts[{uint32_t(primitive),layout.low,layout.high,layout.a,layout.b,layout.c,stages}];
        ++counts.packets;
        counts.vertices += count;
        counts.expanded += topology == TriangleTopology::List ? vertices.size() : 3*(count-2);
    }
    if (callbacks_.adjustProjection && !vertices.empty()) {
        const auto map = bp_[0x28] & 7;
        const auto image = bp_[0x88 + (map & 3) + (map >= 4 ? 0x20 : 0)];
        state.clipX = callbacks_.adjustProjection(primitive, state.images[0] ? (image & 1023)+1 : 0,
                                                  state.images[0] ? ((image >> 10) & 1023)+1 : 0, vertices);
    }
    if (callbacks_.observeDraw && !vertices.empty())
        callbacks_.observeDraw(*this,primitive,vertices,state.indirect ? generators : stages);
    std::span<const MotionVertex> motion;
    if (callbacks_.motion && !vertices.empty()) motion = callbacks_.motion(vertices);
    renderer_.DrawTriangles(vertices,state,topology,motion);
}
}
