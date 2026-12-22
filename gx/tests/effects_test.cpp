// SPDX-License-Identifier: GPL-3.0-only
#include "gx/display.h"
#include "gx/profile.h"
#include <bit>
#include <format>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace key::gx;
using Pixel = std::array<uint8_t,4>;
using Point = std::array<float,2>;
constexpr Pixel black{0,0,0,255}, white{255,255,255,255};

Pixel Texel(unsigned x,unsigned y) {
    return {uint8_t(16+x*40),uint8_t(32+y*40),64,255};
}

struct Fixture {
    D3D11Renderer gpu;
    std::array<uint8_t,128> ram{};
    Display display{gpu,{.read=[&](uint32_t at,uint32_t n) {
        if ((at!=256 && at!=320) || n!=64) throw std::runtime_error("Unexpected texture lookup");
        return std::span(ram).subspan(at-256,n);
    }}};
    CommandProcessor cp{{},[&](auto packet,const auto& layout){ display.Submit(packet,layout); }};

    void BP(uint8_t reg,unsigned v) {
        cp.Feed(std::array<uint8_t,5>{0x61,reg,uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)});
    }
    void XF(unsigned reg,uint32_t v) {
        cp.Feed(std::array<uint8_t,9>{0x10,0,0,uint8_t(reg>>8),uint8_t(reg),
                                    uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)});
    }
    void Float(unsigned reg,float v) { XF(reg,std::bit_cast<uint32_t>(v)); }
    void Put(unsigned index,Pixel pixel) {
        const auto offset=(index/16)*64+2*(index%16);
        ram[offset]=pixel[3]; ram[offset+1]=pixel[0];
        ram[offset+32]=pixel[1]; ram[offset+33]=pixel[2];
    }
    explicit Fixture(Adapter adapter) : gpu(16,16,adapter) {
        for (unsigned i=0; i<16; ++i) {
            Put(i,Texel(i%4,i/4));
            Put(i+16,{7,131,130,129});
        }
        constexpr uint8_t layout[]{8,0x50,0,0,2,0, 8,0x60,0,0,0,1, 8,0x70,0x41,0x37,0x70,8};
        cp.Feed(layout);
        BP(0x21,0xF00F); BP(0x41,0x18); BP(0xF3,0x3F0000);
        Float(0x101A,8); Float(0x101B,-8); Float(0x101D,350); Float(0x101E,350);
        Float(0x1020,0.125f); Float(0x1021,-1); Float(0x1022,-0.125f); Float(0x1023,1);
        XF(0x1026,1); Float(0,1); Float(5,1); XF(0x100C,0xFFFFFFFF);
        BP(0xC0,0x08FFFA); BP(0xC1,0x08FFD0);
        for (unsigned i=0; i<3; ++i) {
            XF(0x1040+i,0x280);
            BP(0x30+i*2,3); BP(0x31+i*2,3);
        }
    }
    void Direct() {
        BP(0,1); BP(0x28,0x40);
        BP(0x88,0x600C03); BP(0x94,8);
        BP(0xC0,0x08FFF8); BP(0xC1,0x08FFC0);
    }
    void Draw(uint8_t op,std::initializer_list<Point> vertices,float st=0) {
        std::vector<uint8_t> data{op,0,uint8_t(vertices.size())};
        for (const auto& p : vertices) {
            for (float f : {p[0],p[1],st,st}) {
                const auto word=std::bit_cast<uint32_t>(f);
                for (int j=24; j>=0; j-=8) data.push_back(uint8_t(word>>j));
            }
        }
        for (uint8_t byte : data) cp.Feed({&byte,1});
    }
    void Quad(float st=0.375f) { Draw(0x80,{{0,0},{16,0},{16,16},{0,16}},st); }
    void Check(unsigned x,unsigned y,Pixel expected,const char* label) {
        const auto pixels=gpu.ReadRgba8();
        const auto* c=pixels.data()+4*(y*16+x);
        if (Pixel{c[0],c[1],c[2],c[3]}!=expected)
            throw std::runtime_error(std::format("{} at {},{} got {},{},{},{}",label,x,y,c[0],c[1],c[2],c[3]));
    }
};

void IndexedTriangles(Fixture& f) {
    f.BP(0x41,0x4B9); // SrcAlpha, InvSrcAlpha
    const auto render = [&](bool indexed, unsigned cull) {
        f.gpu.Clear({0,0,0,1});
        f.BP(0,cull<<14);
        f.XF(0x100C,0xFF000080);
        f.Draw(0x90,{{0,0},{16,0},{0,16}});
        f.XF(0x100C,0x00FF0080);
        if (indexed) f.Draw(0x98,{{0,16},{0,0},{8,16},{8,0},{16,16},{16,0}});
        else f.Draw(0x90,{{0,16},{0,0},{8,16}, {8,16},{0,0},{8,0},
                          {8,16},{8,0},{16,16}, {16,16},{8,0},{16,0}});
        f.XF(0x100C,0x0000FF80);
        if (indexed) f.Draw(0xA0,{{8,8},{2,2},{14,2},{14,14},{2,14}});
        else f.Draw(0x90,{{8,8},{2,2},{14,2}, {8,8},{14,2},{14,14}, {8,8},{14,14},{2,14}});
        f.XF(0x100C,0xFFFFFF80);
        f.Draw(0x90,{{16,0},{16,16},{0,16}});
        return f.gpu.ReadRgba8();
    };
    for (unsigned cull : {1u,2u}) {
        const auto expected = render(false,cull);
        const auto before = f.gpu.Stats().draws;
        DrawProfile profile;
        f.gpu.SetProfile(&profile);
        const auto actual = render(true,cull);
        f.gpu.SetProfile(nullptr);
        const bool visible = actual[1] != 0;
        if (expected!=actual || visible!=(cull==1))
            throw std::runtime_error("Indexed winding, culling or blend order");
        uint64_t expanded = 0;
        for (const auto& [layout,counts] : profile.layouts) expanded += counts.expanded;
        if (f.gpu.Stats().draws!=before+1 || profile.vertexBytes!=17*sizeof(ScreenVertex) ||
            profile.indexBytes!=27*sizeof(uint16_t) || expanded!=27)
            throw std::runtime_error("Mixed triangle batch split or expanded");
    }
    f.XF(0x100C,0xFFFFFFFF);
    f.BP(0x41,0x18);
    f.gpu.Clear({0,0,0,1});
}

void IndexLimits(Fixture& f) {
    GxDrawState state{};
    state.blend = 0x18;
    state.tev.stages[0] = {0x8FFFA,0x8FFD0,0,1};
    // Only the last triangle covers pixels. Its last index must be 65534
    // even with a pending packet, after buffer growth and again after wrap.
    std::vector<ScreenVertex> fan(UINT16_MAX, ScreenVertex{-1,1,white});
    fan[fan.size()-2].x = 1;
    fan.back().y = -1;
    for (unsigned pass=0; pass<2; ++pass) {
        f.gpu.Clear({0,0,0,1});
        const auto before = f.gpu.Stats().draws;
        f.gpu.DrawTriangles(std::span(fan).first(4),state,TriangleTopology::Strip);
        f.gpu.DrawTriangles(fan,state,TriangleTopology::Fan);
        f.Check(1,1,white,"Last fan index");
        f.Check(14,14,black,"Fan outside");
        if (f.gpu.Stats().draws!=before+2) throw std::runtime_error("Oversized fan not isolated");
    }
    // A direct caller cannot supply more than one GX packet as a single strip.
    fan.emplace_back();
    try {
        f.gpu.DrawTriangles(fan,state,TriangleTopology::Strip);
        throw std::runtime_error("Out-of-range strip accepted");
    } catch (const std::invalid_argument&) {}
    f.gpu.Clear({0,0,0,1});
}

void Primitives(Fixture& f) {
    f.BP(0,0xC000); // Face culling must not discard expanded points or lines.
    f.BP(0x22,12 | (24<<8));
    const auto before=f.gpu.Stats().draws;
    f.Draw(0xB0,{{6,6}});
    f.Draw(0xA8,{{6,6},{6,6}});
    f.Check(6,6,black,"Degenerate line");
    if (f.gpu.Stats().draws!=before) throw std::runtime_error("Empty strip or degenerate line submitted");
    f.Draw(0xA8,{{2,3},{12,3},{12,12},{2,12}});
    f.Check(5,2,white,"Line width top"); f.Check(5,3,white,"Line width bottom");
    f.Check(5,1,black,"Line width outside"); f.Check(5,12,white,"Second segment");
    f.Check(12,6,black,"Independent segments joined");
    f.Draw(0xB0,{{2,3},{12,3},{12,12}});
    f.Check(11,6,white,"Strip vertical left"); f.Check(12,6,white,"Strip vertical right");
    f.Check(13,6,black,"Strip outside");
    f.Draw(0xB8,{{6,7}});
    f.Check(4,5,white,"Point corner"); f.Check(7,8,white,"Point extent");
    f.Check(8,8,black,"Point outside");
    f.Direct();
    f.BP(0x22,24 | (24<<8) | (5<<16) | (5<<19));
    f.BP(0x30,3 | (3<<18));
    f.Draw(0xB8,{{8,8}});
    f.Check(6,6,Texel(0,0),"Point ST start"); f.Check(9,9,Texel(3,3),"Point ST end");
    f.Draw(0xA8,{{2,8},{14,8}});
    f.Check(6,9,Texel(3,0),"Line S offset");
    f.Draw(0xA8,{{12,14},{12,2}});
    f.Check(13,9,Texel(3,0),"Vertical line S offset");
    f.BP(0x30,3);
    f.Draw(0xB8,{{8,8}});
    f.Check(9,9,Texel(0,0),"Disabled point offset");
}

void RasterChannels(Fixture& f) {
    // Fountain Gardens pole: texture * COLOR0, then add COLOR1 without a texture.
    f.Direct();
    f.XF(0x100B,0x11213141); f.XF(0x100D,0xFFFFFF60);
    f.XF(0x100F,0x202); f.XF(0x1011,0);
    f.BP(0,0x421); f.BP(0x28,0x0BF040);
    f.BP(0xC0,0x08F8AF); f.BP(0xC1,0x08F2F0);
    f.BP(0xC2,0x08AFF0); f.BP(0xC3,0x08FF80);
    f.Quad();
    f.Check(8,8,{72,104,112,255},"Pole added the wrong raster channel");

    // The bell has the same final addition in stage 3 of the long shader.
    f.BP(0,0xC21); f.BP(0x28,0x03F040); f.BP(0x29,0x0BF03F);
    f.BP(0xC2,0x08FFF0); f.BP(0xC4,0x08FFF0); f.BP(0xC5,0x08FF80);
    f.BP(0xC6,0x08AFF0); f.BP(0xC7,0x08FF80);
    f.Quad();
    f.Check(8,8,{72,104,112,255},"Bell added the wrong raster channel");

    // Changing only TREF must split the batch. COLOR1 alpha uses its own control.
    f.BP(0,0x21); f.BP(0xC0,0x08FFFA); f.BP(0xC1,0x08FFD0);
    f.BP(0x28,0); f.Draw(0x80,{{0,0},{8,0},{8,16},{0,16}});
    f.BP(0x28,1<<7); f.Draw(0x80,{{8,0},{16,0},{16,16},{8,16}});
    f.Check(4,8,white,"Raster 0 batch");
    f.Check(12,8,{16,32,48,96},"Raster 1 material or alpha");
    f.BP(0x28,7<<7); f.Quad();
    f.Check(8,8,{0,0,0,0},"Zero raster channel");
}

void Indirect(Fixture& f) {
    f.Direct();
    // BULLET00 and PLAY01 use a separate map/coord 2 with an identity
    // displacement matrix. The source's A,B,G bytes give (+1,+2,+3).
    f.BP(0,0x10003); f.BP(0x27,0xFFFFD2);
    f.BP(0x8A,0x600C03); f.BP(0x96,10);
    f.BP(6,0x800200); f.BP(7,0x100000); f.BP(8,0x400000);
    f.BP(0x10,0x270);
    f.Quad();
    f.Check(8,8,Texel(2,3),"BULLET00 displacement");
    f.BP(0x10,0x6C270);
    f.Quad();
    f.Check(8,8,Texel(1,2),"PLAY01 zero wrap");
    // Only the signed coefficient changes between these two draws.
    f.BP(0x10,0x270); f.Quad();
    f.BP(6,0x800600); f.Quad();
    f.Check(8,8,Texel(0,3),"Negative coefficient or batch boundary");
    f.BP(6,0x800200);
    f.BP(0,0x10403); f.BP(0x28,0x040040);
    f.BP(0x10,0); f.BP(0x11,0x16C270);
    f.BP(0xC2,0x08FFF8); f.BP(0xC3,0x08FFC0);
    f.Quad();
    f.Check(8,8,Texel(2,3),"Add previous coordinates");
    f.BP(0,0x10003); f.BP(0x10,0);
    f.BP(0x96,99); // An enabled count alone does not require a lookup.
    f.Quad();
    f.Check(8,8,Texel(1,1),"Unused indirect reference or stale shader");

    // Fourth source, second matrix. Shift T only and select texgen 2 with
    // an independent S translation. U (green) supplies the output T.
    f.BP(0x96,10); f.BP(0,0x40003); f.BP(0x27,0x12<<18);
    f.BP(0x26,0x1000); f.BP(9,0x800200); f.BP(10,0); f.BP(11,0x500000);
    f.XF(0x1018,3<<18); f.Float(12,1); f.Float(15,0.25f); f.Float(17,1);
    f.Put(23,{255,129,131,128});
    f.BP(0x10,0x6C473); f.Quad(0.625f);
    f.Check(8,8,Texel(0,1),"Source selection, indirect scale or U column");
    f.XF(0x1018,0); f.BP(0x27,0x12); f.BP(0,0x10003);
    for (unsigned format=1; format<4; ++format) {
        f.Put(21,{0,0,uint8_t(2<<(format+2)),uint8_t(1<<(format+2))});
        f.BP(0x10,0x6C270 | (format<<2)); f.Quad();
        f.Check(8,8,Texel(2,3),"Reduced precision bias");
    }
    f.Put(26,{0,0,64,128});
    f.BP(6,0x400200); // Exponent 17 leaves the dynamic result unchanged.
    f.BP(0x10,0x6CA00); f.Quad(0.625f);
    f.Check(8,8,Texel(1,1),"Dynamic S matrix");
    f.BP(0x10,0x6D200); f.Quad(0.625f);
    f.Check(8,8,Texel(0,0),"Dynamic T matrix");
    f.BP(0x30,67); f.BP(0x10,5<<13); f.Quad(0.25f);
    f.Check(8,8,Texel(1,1),"S wrap at 16 texels");
    f.BP(0x30,3);

    // Bump alpha uses the lower bits of the original sample.
    f.Put(21,{0,0,7,0}); f.BP(0x10,0x104);
    f.BP(0xC0,0x08FFFA); f.BP(0xC1,0x08FFD0);
    f.BP(0x28,5<<7); f.Quad();
    f.Check(8,8,{224,224,224,224},"Bump alpha");
    f.BP(0x28,6<<7); f.Quad();
    f.Check(8,8,{231,231,231,231},"Normalized bump alpha");
    f.XF(0x100D,0x12345678); f.XF(0x100F,0);
    f.BP(0,0x10023); f.BP(0x28,1<<7); f.Quad();
    f.Check(8,8,{18,52,86,120},"Indirect raster 1");
}
}

int main(int argc,char** argv) {
    if (argc>2 || (argc==2 && std::string_view(argv[1])!="--hardware")) return 2;
    try {
        Fixture f(argc==2 ? Adapter::Hardware : Adapter::Warp);
        IndexedTriangles(f);
        IndexLimits(f);
        Primitives(f);
        RasterChannels(f);
        Indirect(f);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
