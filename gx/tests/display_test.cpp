// SPDX-License-Identifier: GPL-3.0-only
#include "gx/display.h"
#include "gx/profile.h"
#include "gx/texture.h"
#include <algorithm>
#include <bit>
#include <iostream>
#include <stdexcept>

namespace {
using namespace key::gx;
void Check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
void TestTextures() {
    std::array<uint8_t,32> tile{};
    tile[0] = 0x12;
    std::array<uint8_t,6> palette{0,0,0xF8,0,0x07,0xE0};
    auto indexed = TextureImage::Decode(0x800001);
    Check(indexed.Rgba(tile,palette,1) == std::vector<uint8_t>({255,0,0,255,0,255,0,255}),
          "C4 TLUT nibble order or RGB565 decoding");
    auto compressed = TextureImage::Decode(0xE00003);
    tile = {0xF8,0,0,0x1F,0x1B};
    Check(compressed.Rgba(tile) == std::vector<uint8_t>({255,0,0,255,0,0,255,255,
                                                        159,0,95,255,95,0,159,255}),
          "CMPR selector order or interpolation");
    std::array<uint8_t,128> tiles{};
    // 9x9 covers all four sub-block offsets and partial tiles on both axes.
    constexpr unsigned extent = (8<<10) | 8;
    for (unsigned i=0; i<16; ++i) {
        tiles[8*i+1] = i; // blue in the first RGB565 endpoint
        tiles[8*i+2] = 0xF8;
        tiles[8*i+4] = 0x1B;
    }
    const auto cmpr = TextureImage::Decode(0xE00000 | extent).Rgba(tiles);
    Check(cmpr[12] == 127 && cmpr[15] == 0 && cmpr[4*4+2] == 8 &&
          cmpr[4*36+2] == 16 && cmpr[4*40+2] == 24 && cmpr[4*80+2] == 99,
          "CMPR transparent RGB, sub-block order or tile clipping");
    tiles[0] = 0xF3;
    tiles[96] = 0xB0;
    const auto i4 = TextureImage::Decode(extent).Rgba(tiles);
    Check(i4[0] == 255 && i4[7] == 51 && i4[4*80] == 187 && i4.back() == 187,
          "I4 nibble replication or partial tile");
}

void TestTextureEviction(D3D11Renderer& renderer, std::span<const uint8_t> setup,
                         std::span<const uint8_t> quad) {
    std::array<uint8_t,64> tile{};
    Display display(renderer, {.read = [&](uint32_t, uint32_t) { return std::span(tile); }});
    CommandProcessor cp({}, [&](auto bytes, const auto& layout) { display.Submit(bytes, layout); });
    cp.Feed(setup);
    const auto sample = [&](unsigned slot) {
        cp.Feed(std::array<uint8_t,5>{0x61,0x94,0,uint8_t(slot>>8),uint8_t(slot)});
        cp.Feed(quad);
    };
    for (unsigned i=0; i<2048; ++i) sample(i*2);
    const auto before = renderer.Stats().uploads;
    sample(0);
    sample(4096);
    sample(0);
    Check(renderer.Stats().uploads == before+1, "Cache overflow discarded a hot texture");
    sample(2);
    Check(renderer.Stats().uploads == before+2, "Oldest texture was not evicted");
    tile[1] = 1;
    sample(2);
    Check(renderer.Stats().uploads == before+3, "Recent texture skipped same-address validation");
    renderer.Clear({0,0,0,1});
}

void TestTextureEpoch(D3D11Renderer& renderer, std::span<const uint8_t> setup,
                      std::span<const uint8_t> quad) {
    std::array<uint8_t,64> tile{};
    for (unsigned i=0; i<16; ++i) tile[2*i]=tile[2*i+1]=255;
    std::array<uint8_t,32> red{0xF8,0}, green{7,0xE0};
    uint64_t epoch=1;
    unsigned reads=0;
    Display display(renderer,{
        .read = [&](uint32_t at,uint32_t n) -> std::span<const uint8_t> {
            if (at==0x200 && n==32) return red;
            if (at==0x220 && n==32) return green;
            Check(at==0x100 && (n==32 || n==64),"Unexpected texture read");
            ++reads;
            return std::span(tile).first(n);
        },
        .textureDestination = [&](uint32_t at,uint32_t n) {
            Check(at==0x100 && n==64,"Unexpected texture destination");
            return std::span(tile);
        },
        .textureEpoch = [&]{ return epoch; }
    });
    std::vector<uint8_t> list;
    for (unsigned i=0; i<385; ++i) list.insert(list.end(),quad.begin(),quad.end());
    list.resize((list.size()+31)&~size_t(31));
    CommandProcessor cp([&](uint32_t at,uint32_t n) {
        Check(at==0x400 && n==list.size(),"Display list range");
        return std::span(list);
    },[&](auto packet,const auto& layout){ display.Submit(packet,layout); });
    const auto bp=[&](uint32_t v) {
        cp.Feed(std::array<uint8_t,5>{0x61,uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)});
    };
    cp.Feed(setup);
    bp(0x41000018); bp(0xC008FFF8); bp(0xC108FFC0);
    const std::array<uint8_t,9> call{0x40,0,0,4,0,0,0,uint8_t(list.size()>>8),uint8_t(list.size())};
    DrawProfile profile;
    renderer.SetProfile(&profile);
    cp.Feed(setup);
    Check(profile.cpWrites == 3 && !profile.cpChanges && profile.xfWords == 10 && !profile.xfChanges,
          "Duplicate CP/XF writes counted as changes");
    bp(0x41000018); bp(0xC008FFF8); bp(0xC108FFC0);
    profile = {};
    bp(0xFE000000); bp(0x41000000); // Masked write cannot change blend state.
    cp.Feed(call);
    Check(reads==1 && cp.Stats().draws==385 && renderer.ReadRgba8()[0]==255,"Repeated list texture reads");
    const auto counts = profile.layouts.at({0x80,0x200,1,0x41377008,0,0,1});
    Check(profile.bpWrites == 2 && profile.bpChanges == 1 && profile.layouts.size() == 1 &&
          counts.packets == 385 && counts.vertices == 385*4 && counts.expanded == 385*6 &&
          profile.preparations == 385 && profile.binds == 1 && !profile.indirectBinds &&
          profile.vertexBytes == 385*6*sizeof(ScreenVertex) && profile.textureRequests == 385 &&
          profile.sourceReads == 1 && profile.sourceBytes == 64 && !profile.snapshotHits,
          "Draw profile lost layout, cache or final flush counters");
    renderer.SetProfile(nullptr);
    ++epoch;
    for (unsigned i=0; i<16; ++i) { tile[2*i+1]=0; tile[2*i+32]=255; }
    cp.Feed(call);
    Check(reads==2 && renderer.ReadRgba8()[1]==255,"Missed guest write between bursts");
    Check(profile.preparations == 385 && profile.binds == 1, "Detached profile still receiving draws");

    // An EFB copy can replace a validated image before the CPU runs again.
    renderer.Clear({0,0,1,1});
    bp(0x4A000C03); bp(0x4B000008); bp(0x4D000002); bp(0x52010063);
    renderer.Clear({0,0,0,1});
    cp.Feed(quad);
    Check(reads==3 && renderer.ReadRgba8()[2]==255,"Stale texture after same-burst EFB copy");

    ++epoch;
    tile.fill(0);
    bp(0x88800C03); bp(0x98000400); bp(0x64000010); bp(0x65000400);
    cp.Feed(quad);
    Check(renderer.ReadRgba8()[0]==255,"Initial palette");
    bp(0x64000011); bp(0x65000400);
    cp.Feed(quad);
    Check(renderer.ReadRgba8()[1]==255,"Missed same-slot palette replacement");
    renderer.Clear({0,0,0,1});
}

void TestDeferredCopies(std::span<const uint8_t> setup, std::span<const uint8_t> quad, RenderQuality quality = {}) {
    D3D11Renderer renderer(16, 16, Adapter::Warp, quality);
    std::vector<uint8_t> ram(1024);
    Display::Writeback pending;
    bool presented = false;
    unsigned reads = 0;
    Display display(renderer, {
        .read = [&](uint32_t at, uint32_t size) -> std::span<const uint8_t> {
            Check(!pending && at == 0x100 && size == ram.size(), "Unexpected RAM read");
            ++reads;
            return ram;
        },
        .copy = [&](const auto&, auto pixels) { presented = pixels.empty(); },
        .defer = [&](uint32_t at, uint32_t size, bool xfb, Display::Writeback write) {
            Check(!pending && at == 0x100 && (xfb ? size == 512 : size == ram.size()), "Wrong copy range");
            pending = std::move(write);
            return true;
        }
    });
    CommandProcessor cp({}, [&](auto bytes, const auto& layout) { display.Submit(bytes, layout); });
    auto bp = [&](uint8_t reg, uint32_t v) {
        display.Submit(std::array<uint8_t,5>{0x61,reg,uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)}, {});
    };
    // Set up the same projection and texture coordinates as the direct quad.
    cp.Feed(setup);
    bp(0x4A,0x3C0F); bp(0x4B,8); bp(0x4D,8); bp(0x88,0x603C0F);
    renderer.Clear({0,1,0,0});
    bp(0x52,0x10863);
    DrawProfile profile;
    renderer.SetProfile(&profile);
    cp.Feed(quad);
    const auto green = renderer.ReadRgba8();
    renderer.SetProfile(nullptr);
    Check(profile.snapshotHits == 1 && !profile.sourceReads, "Direct snapshot counted as RAM read");
    Check(!reads && green[1] == 255 && green[3] == 255, "Direct opaque snapshot or clear order");
    pending(ram);
    pending = {};
    Check(ram[0] == 255 && ram[32] == 255, "Wrong full tile writeback");
    // A CPU store after materialization must supersede the GPU copy.
    for (unsigned i = 0; i < 16; ++i) {
        ram[2*i+1] = 255;
        ram[2*i+32] = 0;
    }
    cp.Feed(quad);
    const auto frame = renderer.ReadRgba8();
    Check(reads == 1 && frame[0] == 255 && frame[1] == 0, "Stale resident texture");

    // Exercise nonuniform 2x2 blocks, including ties on the triangle edge.
    std::vector<uint8_t> tri{0x90,0,3};
    const auto vertex = [&](float x, float y) {
        for (float f : {x,y}) {
            const auto u = std::bit_cast<uint32_t>(f);
            for (int s = 24; s >= 0; s -= 8) tri.push_back(u >> s);
        }
        tri.insert(tri.end(), {1,3,255,0});
    };
    vertex(-1,1); vertex(1,1); vertex(-1,-1);
    renderer.Submit(tri, {0x2200,0,0x16008});
    const auto original = renderer.ReadRgba8();
    ram.resize(256);
    bp(0x4D,4); bp(0x52,0x10263);
    pending(ram);
    pending = {};
    std::vector<uint8_t> expected(256);
    TextureCopy{0x100,6,0,0,16,16,8,8,128,128,2,256}.WriteColor(original,16,16,false,expected);
    Check(ram == expected, "Half snapshot differs from synchronous averaging");
    bp(0x4D,1); bp(0x4E,256); bp(0x52,0x4803);
    ram.resize(512);
    pending(ram);
    Check(presented && display.TakeLastFrame() == original &&
          ram == EncodeLinearXfb({0x100,16,16,32,512},original), "Deferred XFB or last frame");
}

void TestPartialTexture(std::span<const uint8_t> setup, std::span<const uint8_t> quad, RenderQuality quality) {
    D3D11Renderer renderer(16, 16, Adapter::Warp, quality);
    constexpr uint32_t base = 0x100, prefix = 256;
    constexpr TextureCopy half{base,6,0,0,16,16,8,8,128,128,2,prefix};
    std::array<uint8_t,1024> ram{};
    // Make every tile distinct, including the otherwise untouched alpha plane.
    for (unsigned i=0; i<ram.size(); ++i) ram[i] = uint8_t(i*13 + (i/64)*37);
    Display::Writeback pending, xfb, full, spare;
    uint32_t xfbAt = 0;
    uint64_t epoch = 1;
    unsigned writebacks = 0;
    const auto read = [&](uint32_t at, uint32_t size) -> std::span<const uint8_t> {
        Check(at >= base && at+size <= base+ram.size(), "Bad partial texture range");
        if (full) {
            full(ram);
            full = {};
            ++writebacks;
        }
        const bool touchesXfb = xfb && at < xfbAt+512 && xfbAt < at+size;
        if (pending && (at < base+prefix || (touchesXfb && xfbAt < base+prefix))) {
            pending(std::span(ram).first(prefix));
            pending = {};
            ++writebacks;
        }
        if (touchesXfb) {
            xfb(std::span(ram).subspan(xfbAt-base,512));
            xfb = {};
            ++writebacks;
        }
        return std::span(ram).subspan(at-base,size);
    };
    Display display(renderer, {
        .read = read,
        .copy = [](const auto&,auto pixels){ Check(pixels.empty(), "Unexpected synchronous XFB"); },
        .defer = [&](uint32_t at,uint32_t size,bool isXfb,Display::Writeback write) {
            if (isXfb) {
                xfbAt = at;
                xfb = std::move(write);
            } else if (at==base && size==ram.size()) {
                full = std::move(write);
            } else if (at==base+ram.size() && size==prefix) {
                spare = std::move(write);
            } else {
                Check(at==base && size==prefix, "Wrong partial copy");
                pending = std::move(write);
            }
            return true;
        },
        .textureEpoch = [&]{return epoch;}
    });
    CommandProcessor cp({}, [&](auto packet,const auto& layout){ display.Submit(packet,layout); });
    auto bp = [&](uint8_t reg, uint32_t v) {
        cp.Feed(std::array<uint8_t,5>{0x61,reg,uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)});
    };
    cp.Feed(setup);
    bp(0x41,0x18); bp(0xC0,0x08FFF8); bp(0xC1,0x08FFC0);
    bp(0x4A,0x3C0F); bp(0x88,0x603C0F);
    cp.Feed(quad);
    auto expected = ram;
    half.WriteColor(renderer.ReadRgba8(),16,16,false,expected);
    const auto copy = [&] {
        bp(0x4B,base>>5); bp(0x4D,4); bp(0x52,0x10263);
    };
    copy();
    bp(0x4B,(base+1024)>>5); bp(0x4D,1); bp(0x4E,256); bp(0x52,0x4803);
    DrawProfile profile;
    renderer.SetProfile(&profile);
    const auto uploads = renderer.Stats().uploads;
    ++epoch;
    cp.Feed(quad);
    cp.Feed(quad);
    ++epoch;
    cp.Feed(quad);
    const auto pixels = renderer.ReadRgba8();
    Check(!writebacks && renderer.Stats().uploads==uploads && profile.composites==1 &&
          profile.compositeHits==3 && profile.sourceReads==2 && profile.sourceBytes==2*(1024-prefix),
          "Composite read the prefix, uploaded or re-dispatched");
    Check(std::ranges::equal(read(base,1024),expected) && writebacks==1, "Composite changed RAM writeback");
    ++epoch;
    cp.Feed(quad);
    Check(renderer.ReadRgba8()==pixels, "Composite differs from materialized GX tile stream");

    // A same-address guest store outside the pending prefix must be visible
    // even if the composite was sampled from this copy in an earlier burst.
    renderer.Clear({0,1,0,0});
    copy();
    ++epoch;
    cp.Feed(quad);
    const auto before = renderer.ReadRgba8();
    ram[prefix+1] ^= 255;
    ++epoch;
    cp.Feed(quad);
    const auto after = renderer.ReadRgba8();
    Check(before!=after && writebacks==2 && profile.composites==2 && profile.tailChanges==1 &&
          after[1]==255 && after[0]==0, "Tail write did not invalidate the composite");

    // An overlapping XFB only replaces the last 32 prefix bytes. Its older
    // producer is still alive but no longer represents the whole prefix.
    copy();
    bp(0x4B,(base+prefix-32)>>5); bp(0x4D,1); bp(0x52,0x4803);
    ++epoch;
    cp.Feed(quad);
    Check(writebacks==4 && profile.composites==2 && profile.tailChanges==1 &&
          !pending && !xfb, "Overlapping XFB left the partial snapshot eligible");
    // A disjoint half copy displaces the most recent texture, but not the
    // earlier full image. Keep its native tiles for two successive prefixes.
    renderer.Clear({0,1,0,0});
    bp(0x4B,base>>5); bp(0x4D,8); bp(0x52,0x10063);
    bp(0x4B,(base+1024)>>5); bp(0x4D,4); bp(0x52,0x10263);
    renderer.Clear({0,0,0,0});
    profile = {};
    cp.Feed(quad);
    Check(renderer.ReadRgba8()[1]==255 && profile.snapshotHits==1 && full && spare,
          "Disjoint copy lost the full snapshot");
    for (unsigned channel : {0u,2u}) {
        std::array<float,4> color{};
        color[channel] = 1;
        renderer.Clear(color);
        copy();
        cp.Feed(quad);
        cp.Feed(quad);
        const auto result = renderer.ReadRgba8();
        for (unsigned i=0; i<256; ++i)
            Check(result[i*4+(i<64 ? channel : 1)]==255 && result[i*4+3]==255,
                  "Stale prefix or lost GPU tail");
    }
    Check(profile.gpuBaseComposites==2 && profile.composites==2 && profile.compositeHits==4 &&
          !profile.sourceReads && writebacks==4, "Resident composition touched RAM");
    // Accessing just the tail releases the full producer. A subsequent
    // guest write must supersede the previously composed background.
    read(base+prefix,1);
    ram[prefix+1] = 255;
    ++epoch;
    cp.Feed(quad);
    const auto modified = renderer.ReadRgba8();
    Check(!full && !pending && writebacks==6 && modified[4*64]==255 && modified[4*64+1]==255 &&
          modified[2]==255, "Expired full snapshot hid a tail store");
    renderer.SetProfile(nullptr);
}

void TestTevSwaps(D3D11Renderer& renderer, std::span<const uint8_t> setup,
                  std::span<const uint8_t> quad) {
    std::array<uint8_t,64> tile{};
    for (unsigned i=0; i<16; ++i) {
        tile[2*i] = 128; tile[2*i+1] = 16;
        tile[32+2*i] = 48; tile[33+2*i] = 96;
    }
    Display display(renderer, {.read = [&](uint32_t, uint32_t) { return std::span(tile); }});
    CommandProcessor cp({}, [&](auto bytes, const auto& layout) { display.Submit(bytes,layout); });
    cp.Feed(setup);
    auto bp = [&](uint32_t v) {
        cp.Feed(std::array<uint8_t,5>{0x61,uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)});
    };
    // Pause menu: isolate R/G/B in three registers, sum them and modulate
    // by white. Choose blue/red/green constants so missed swaps are visible.
    bp(0x00001812); bp(0x41000018);
    bp(0x283C03C0); bp(0x293803C0); bp(0x2A380380); bp(0x2B000049);
    bp(0x89600C03); bp(0x95000008);
    cp.Feed(std::array<uint8_t,9>{0x10,0,0,0x10,0x0C,255,255,255,255});
    bp(0xE18000FF); bp(0xE28000FF); bp(0xE58FF000);
    bp(0xF60340C4); bp(0xF70000EE); // K0, K1, K2 and RGBA
    bp(0xF8000000); bp(0xF900000C); // RRRA
    bp(0xFA000005); bp(0xFB00000D); // GGGA
    bp(0xFC00000A); bp(0xFD00000E); // BBBA
    bp(0xC040FE8F); bp(0xC1005CF4);
    bp(0xC280FE8F); bp(0xC300FF88);
    bp(0xC4C0FE8F); bp(0xC500FF8C);
    bp(0xC600FC2F); bp(0xC700FF80);
    bp(0xC800FC40); bp(0xC900FF80);
    bp(0xCA00FC60); bp(0xCB00FF80);
    bp(0xCC08FA0F); bp(0xCD08F670);
    cp.Feed(quad);
    const auto menu = renderer.ReadRgba8();
    Check(menu[0] == 48 && menu[1] == 96 && menu[2] == 16 && menu[3] == 128,
          "Pause menu TEV swap tables or shared constant selectors");

    // Change only table 0 between draws. A zero map (RRRR) is valid and
    // must end the previous batch. Use a separate raster table for alpha.
    bp(0x00000011); bp(0x28000040);
    bp(0xC008FFF8); bp(0xC108FFD2);
    cp.Feed(std::array<uint8_t,9>{0x10,0,0,0x10,0x0C,11,22,33,44});
    bp(0xFB000009); // GGGB
    cp.Feed(quad);
    bp(0xFE00000F); bp(0xF6000000);
    bp(0xFE00000F); bp(0xF7000000);
    cp.Feed(quad);
    const auto swapped = renderer.ReadRgba8();
    Check(swapped[0] == 16 && swapped[1] == 16 && swapped[2] == 16 && swapped[3] == 33,
          "TEV table update or independent raster alpha swap");

    bp(0xFC000006); bp(0xFD000003); // BGAR
    bp(0xC008FFFA); bp(0xC108FFCB); // Raster RGB from table 3, texture alpha from table 2.
    cp.Feed(quad);
    const auto mixed = renderer.ReadRgba8();
    Check(mixed[0] == 33 && mixed[1] == 22 && mixed[2] == 44 && mixed[3] == 96,
          "TEV raster color and texture alpha swap");
    renderer.Clear({0,0,0,1});
}

void TestTevArithmetic(D3D11Renderer& renderer, std::span<const uint8_t> setup,
                       std::span<const uint8_t> quad) {
    std::array<uint8_t,64> tile{};
    for (unsigned i=0; i<16; ++i) {
        tile[2*i]=200; tile[2*i+1]=16;
        tile[32+2*i]=48; tile[33+2*i]=96;
    }
    Display display(renderer, {.read = [&](uint32_t, uint32_t) { return std::span(tile); }});
    CommandProcessor cp({}, [&](auto bytes, const auto& layout) { display.Submit(bytes,layout); });
    cp.Feed(setup);
    const auto bp = [&](uint32_t v) {
        cp.Feed(std::array<uint8_t,5>{0x61,uint8_t(v>>24),uint8_t(v>>16),uint8_t(v>>8),uint8_t(v)});
    };
    const auto checkPixel = [&](std::array<uint8_t,4> expected, const char* message) {
        cp.Feed(quad);
        const auto pixels=renderer.ReadRgba8();
        Check(std::equal(expected.begin(),expected.end(),pixels.begin()),message);
    };
    bp(0x41000018); // No blending. PREV = (120,110,140,80).
    bp(0x28000040); // The scale and rounding cases read raster alpha 0.
    bp(0xE0050078); bp(0xE106E08C);
    cp.Feed(std::array<uint8_t,9>{0x10,0,0,0x10,0x0C,255,255,255,255});
    // PLAY01 subtracts texture RGB from PREV. PGW10008 biases alpha by -128.
    bp(0xC00C8FF0); bp(0xC10AF2F0);
    checkPixel({104,62,44,72},"TEV texture subtraction or negative alpha bias");
    // (PREV + 128 + texture) / 2 and (128 - texture.a * 64/256) * 2.
    cp.Feed(std::array<uint8_t,9>{0x10,0,0,0x10,0x0C,255,255,255,64});
    bp(0xC0398FF0); bp(0xC11DF2F0);
    checkPixel({132,143,182,156},"TEV bias before independent scales and clamp");
    bp(0xC02A8FF0); bp(0xC10C9F80);
    checkPixel({32,120,255,0},"TEV negative RGB bias, 4x scale and alpha underflow");
    // At weight 8, red contributes 0.5 and green contributes 1.5.
    // Halfway cases round toward the larger final value for either sign.
    cp.Feed(std::array<uint8_t,9>{0x10,0,0,0x10,0x0C,255,255,255,8});
    bp(0xC008F8B0); bp(0xC108FF80);
    checkPixel({121,112,143,80},"TEV additive interpolation rounding");
    bp(0xC00CF8B0);
    checkPixel({120,109,137,80},"TEV subtractive interpolation rounding");
    // Keep negative RGB in REG0 until the second stage reads it through D.
    bp(0x00000411); bp(0xC0448FFF); bp(0xC100FF80);
    bp(0xC209FFF2); bp(0xC309FF80);
    checkPixel({112,80,32,208},"TEV signed intermediate or positive bias");

    // Bias 3 selects comparison independently in each combiner.
    bp(0x00000011);
    for (bool alpha : {false,true}) {
        bp(alpha ? 0xC0098FFF : 0xC00B8FFF);
        bp(alpha ? 0xC10BFFF0 : 0xC10AFFF0);
        bool rejected=false;
        try { display.Submit(quad,{0x200,1,0x41377008}); }
        catch (const std::runtime_error& e) {
            rejected=std::string_view(e.what()).starts_with("Unsupported TEV comparison stage 0");
        }
        Check(rejected,"TEV compare mode accepted as regular arithmetic");
    }
    renderer.Clear({0,0,0,1});
}

void TestVertexMatrices(D3D11Renderer& renderer, std::span<const uint8_t> setup) {
    std::array<uint8_t,0x300> ram{};
    const auto number = [&](unsigned at,float value) {
        const auto bits=std::bit_cast<uint32_t>(value);
        for (unsigned i=0; i<4; ++i) ram[at+i]=bits>>(24-8*i);
    };
    for (unsigned i=0; i<16; ++i) {
        ram[0x100+2*i]=255;
        ram[0x100+2*i+(i<8 ? 1 : 33)]=255; // Red top half, blue bottom half.
    }
    for (unsigned i=0; i<4; ++i) {
        number(0x180+12*i,(i&1) ? 2.f : -2.f);
        number(0x184+12*i,(i&2) ? -1.f : 1.f);
    }
    number(0x1C8,1.f); // Normal Z
    number(0x1E4,0.125f); // Input T
    number(0x200+28,0.875f); // Texture matrix 30, constant T
    number(0x230+28,0.125f); // Texture matrix 33
    Display display(renderer,{.read = [&](uint32_t at,uint32_t n) {
        Check(at+n<=ram.size(),"Vertex matrix read outside test RAM");
        return std::span(ram).subspan(at,n);
    }});
    CommandProcessor cp({},[&](auto bytes,const auto& layout){ display.Submit(bytes,layout); });
    cp.Feed(setup);
    const auto reg = [&](uint8_t index,uint32_t value) {
        cp.Feed(std::array<uint8_t,6>{8,index,uint8_t(value>>24),uint8_t(value>>16),
                                      uint8_t(value>>8),uint8_t(value)});
    };
    // cloth_fastner_01 uses PNMTXIDX, TEX1MTXIDX, POS8, NRM8 and TEX0_8.
    reg(0x50,0x1405); reg(0x60,2); reg(0x70,0x41377009);
    reg(0xA0,0x180); reg(0xB0,12); reg(0xA1,0x1C0); reg(0xB1,12);
    reg(0xA4,0x1E0); reg(0xB4,8); reg(0xAE,0x200); reg(0xBE,48);
    constexpr uint8_t config[]{
        0x30,0,0,0xB0,0x78, 0x30,0,1,0xB0,0x84, // Indexed XF loads to rows 30 and 33.
        0x10,0,0,0x10,0x41,0,0,2,0x80,
        0x61,0,0,0,0x12, 0x61,0x28,0,0,0x48, 0x61,0x41,0,0,0x18,
        0x61,0xC0,8,0xFF,0xF8, 0x61,0xC1,8,0xFF,0xC0
    };
    cp.Feed(config);
    constexpr uint8_t strip[]{0x98,0,4, 0,0xDE,0,0,0, 0,30,1,0,0,
                              0,33,2,0,0, 0,33,3,0,0};
    for (uint8_t byte : strip) cp.Feed({&byte,1});
    const auto image=renderer.ReadRgba8();
    Check(image[2]==255 && image[62]==255 && image[960]==255 && image[1020]==255,
          "Packed TEX1 matrix index, six-bit mask or interpolation");

    // TEX0 has no override and must still use its XF default. Then enable
    // TEX0 and inactive TEX7 as well. TEX1 is now the second packed index.
    cp.Feed(std::array<uint8_t,5>{0x61,0x28,0,0,0x40});
    cp.Feed(strip);
    const auto fallback=renderer.ReadRgba8();
    Check(fallback[0]==255 && fallback[960]==255,"Matrix override leaked into TEX0");
    reg(0x50,0x1507);
    cp.Feed(std::array<uint8_t,5>{0x61,0x28,0,0,0x48});
    constexpr uint8_t packed[]{0x98,0,4, 0,33,30,0,0,0,0, 0,33,30,0,1,0,0,
                               0,30,33,0,2,0,0, 0,30,33,0,3,0,0};
    cp.Feed(packed);
    Check(renderer.ReadRgba8()==image,"Sparse texture matrix index order or inactive index consumption");
    renderer.Clear({0,0,0,1});
}

void TestDisplay() {
    D3D11Renderer renderer(16, 16, Adapter::Warp);
    std::array<uint8_t,64> texture{};
    // Interleaved XY and ST arrays, one byte per component.
    const std::array<uint8_t,16> positions{254,1,0,0, 2,1,1,0, 254,255,0,1, 2,255,1,1};
    for (unsigned i = 0; i < 16; ++i) {
        texture[2*i] = 255;
        texture[2*i+1] = i < 8 ? 255 : 0;
        texture[2*i+33] = i < 8 ? 0 : 255;
    }
    unsigned copies = 0, views = 0, reads = 0;
    size_t available = positions.size();
    bool clip = false, observed = false, motion = false;
    bool token = false, finish = false;
    Display display(renderer, {
        .read = [&](uint32_t at, uint32_t n) -> std::span<const uint8_t> {
            if (at >= 0x400) {
                ++reads;
                if (at-0x400+n > positions.size()) return {};
                return std::span(positions).subspan(at-0x400,n);
            }
            Check(at == 0x100 && (n == 64 || n == 32), "Texture address or tile size");
            return std::span(texture).first(n);
        },
        .copy = [&](const XfbCopy& copy, auto pixels) {
            Check(copy.width == 16 && copy.height == 16 && copy.address == 0x200, "XFB parameters");
            Check(pixels[0] == 255 && pixels[2] == 0 && pixels[960] == 0 && pixels[962] == 255,
                  "Transformed quad or AR/GB tile order");
            ++copies;
        },
        .token = [&](uint16_t value, bool irq) { token = irq && value == 0x1204; },
        .finish = [&] { finish = true; },
        .textureDestination = [&](uint32_t at, uint32_t n) -> std::span<uint8_t> {
            if (at != 0x100 || n > texture.size()) return {};
            return std::span(texture).first(n);
        },
        .arrayView = [&](uint32_t at) -> std::span<const uint8_t> {
            ++views;
            Check(at == 0x400 || at == 0x402, "Unexpected vertex array base");
            return std::span(positions).first(available).subspan(at-0x400);
        },
        .adjustProjection = [&](unsigned primitive, unsigned w, unsigned h, auto vertices) {
            if (!clip) return 1.f;
            Check(primitive == 0x80 && w == 4 && h == 4 && vertices.size() == 6, "Projection metadata");
            for (auto& v : vertices) v.x *= .75f;
            return .5f;
        },
        .observeDraw = [&](const Display&, unsigned, auto vertices, unsigned) {
            if (clip) observed = vertices[0].x == -.75f;
        },
        .motion = [&](auto vertices) {
            if (clip) motion = observed && vertices[0].x == -.75f;
            return std::span<const MotionVertex>{};
        }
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
    const auto setupStart = stream.size();
    bp(0x00000011); bp(0x4100F4BD); bp(0x280003C0);
    bp(0xF33F0000); bp(0x2100F00F);
    xf(0x101A, std::bit_cast<uint32_t>(8.f)); xf(0x101B, std::bit_cast<uint32_t>(-8.f));
    xf(0x101D, std::bit_cast<uint32_t>(350.f)); xf(0x101E, std::bit_cast<uint32_t>(350.f));
    bp(0xC008248F); bp(0xC1082A70); bp(0xE40FF0FF); bp(0xE50FF0FF);
    bp(0x88600C03); bp(0x94000008);
    xf(0x1040, 0x280); xf(0, 0x3F800000); xf(5, 0x3F800000);
    xf(0x1020, 0x3F000000); xf(0x1022, 0x3F800000); xf(0x1026, 1);
    reg(0x50, 0x200); reg(0x60, 1); reg(0x70, 0x41377008);
    const auto drawStart = stream.size();
    stream.insert(stream.end(), {0x80, 0, 4});
    for (auto v : {0,1,3,2}) {
        for (float value : {(v & 1) ? 2.f : -2.f, (v & 2) ? -1.f : 1.f, float(v & 1), float(v >> 1)})
            word(std::bit_cast<uint32_t>(value));
    }
    const std::vector<uint8_t> quad(stream.begin()+drawStart,stream.end());
    TestTextureEviction(renderer, std::span(stream).subspan(setupStart,drawStart-setupStart), quad);
    TestTextureEpoch(renderer, std::span(stream).subspan(setupStart,drawStart-setupStart), quad);
    TestDeferredCopies(std::span(stream).subspan(setupStart,drawStart-setupStart), quad);
    TestDeferredCopies(std::span(stream).subspan(setupStart,drawStart-setupStart), quad, {3, 4, true});
    TestPartialTexture(std::span(stream).subspan(setupStart,drawStart-setupStart), quad, {});
    TestPartialTexture(std::span(stream).subspan(setupStart,drawStart-setupStart), quad, {3,4,false});
    TestTevSwaps(renderer, std::span(stream).subspan(setupStart,drawStart-setupStart), quad);
    TestTevArithmetic(renderer, std::span(stream).subspan(setupStart,drawStart-setupStart), quad);
    TestVertexMatrices(renderer, std::span(stream).subspan(setupStart,drawStart-setupStart));
    bp(0x4A003C0F); bp(0x4B000010); bp(0x4D000001); bp(0x4E000100); bp(0x52004803);
    cp.Feed(stream);
    Check(copies == 1 && token && finish && cp.Stats().draws == 1, "PE events or quad count");
    Check(renderer.ReadRgba8()[0] == 0, "Clear must follow display copy");
    const auto last = display.TakeLastFrame();
    Check(last.size() == 16*16*4 && last[0] == 255 && last[962] == 255, "Lost pre-clear crash frame");
    clip = true;
    cp.Feed(quad);
    const auto hud = renderer.ReadRgba8();
    Check(motion && hud[3*4] == 0 && hud[4*4] == 255 && hud[11*4] == 255 && hud[12*4] == 0,
          "Projected geometry, observer order or HUD clipping");
    clip = false;
    cp.Feed(quad);
    Check(renderer.ReadRgba8()[0] == 255, "HUD clip leaked to world");

    // The thrown enemy effect reads XYZ even though the packet also has
    // an indexed texture attribute. Generate T=1-Y and Q=Z, then apply a
    // postmatrix. At the midpoint T/Q crosses 0.5. Dividing per vertex
    // would incorrectly move the red/blue boundary down to row 12.
    stream.clear();
    reg(0x60,2); reg(0x70,0x40377009); reg(0xA4,0x402); reg(0xB4,4);
    xf(0x1040,6); xf(0x1018,3<<6); xf(0x1012,1);
    xf(12,0x3F800000); xf(17,0xBF800000); xf(22,0x3F800000);
    xf(0x500,0x3F800000); xf(0x505,0x3F800000); xf(0x507,0x3F800000); xf(0x50A,0x3F800000);
    stream.insert(stream.end(), {0x80,0,4});
    for (auto v : {0,1,3,2}) {
        for (float value : {(v&1) ? 2.f : -2.f, (v&2) ? -1.f : 1.f, (v&2) ? 3.f : 1.f})
            word(std::bit_cast<uint32_t>(value));
        stream.push_back(0);
    }
    cp.Feed(stream);
    const auto projected = renderer.ReadRgba8();
    Check(projected[7*64] == 255 && projected[8*64+2] == 255, "Position-based projective texgen");
    Check(display.DescribeState().find("XF[0x1040]=0x00000006 type=0 source=0 matrix=3") != std::string::npos,
          "Missing texture generator diagnostics");
    stream.clear();
    xf(0x1040,0x180); // Unsupported tangent source must give an actionable diagnostic.
    cp.Feed(stream);
    bool badGenerator = false;
    try { display.Submit(quad, {0x200,1,0x41377008}); }
    catch (const std::runtime_error& e) {
        badGenerator = std::string_view(e.what()).find("texgen[0] XF[0x1040]=0x00000180 type=0 source=3")
                       != std::string_view::npos;
    }
    Check(badGenerator, "Missing failing texgen source or register");
    stream.clear();
    reg(0x60,1); reg(0x70,0x41377008);
    xf(0x1040,0x280); xf(0x1018,0); xf(0x1012,0); xf(22,0);
    cp.Feed(stream);

    // The sixth stage samples the same texture through a separate, flipped
    // coordinate. Exercise the second matrix index register and BP order pair 2.
    stream.clear();
    bp(0x00001416); bp(0x2A068000);
    for (unsigned i = 0; i < 5; ++i) {
        bp(((0xC0 + i*2) << 24) | 0x8FFF0);
        bp(((0xC1 + i*2) << 24) | 0x8FFF0);
    }
    bp(0xCA08FFF8); bp(0xCB08FFC0);
    for (unsigned i = 1; i < 6; ++i) xf(0x1040+i,0x280);
    xf(0x1019,3<<6); xf(12,0x3F800000); xf(17,0xBF800000); xf(19,0x3F800000);
    cp.Feed(stream);
    cp.Feed(quad);
    const auto flipped = renderer.ReadRgba8();
    Check(flipped[2] == 255 && flipped[960] == 255, "Six-stage TEV texture coordinate");
    stream.clear();
    reg(0x50,0x400); reg(0x60,2); reg(0x70,(1<<21) | 2);
    reg(0xA0,0x80000400); reg(0xB0,4); reg(0xA4,0x402); reg(0xB4,4);
    stream.insert(stream.end(), {0x98,0,4, 0,0, 1,1, 2,2, 3,3});
    reg(0x50,0x200); reg(0x60,1); reg(0x70,0x41377008);
    renderer.Clear({0,0,0,1});
    cp.Feed(stream);
    Check(renderer.ReadRgba8() == flipped, "Indexed strip and direct quad disagree");
    views = reads = 0;
    cp.Feed(stream);
    Check(views == 2 && !reads, "Expected one mapped view per array per draw");
    available = 13; // Last XY crosses the page, ST lies entirely beyond it.
    views = 0;
    cp.Feed(stream);
    Check(views == 2 && reads == 2 && renderer.ReadRgba8() == flipped, "Cross-page array fallback");
    available = positions.size();
    const std::array<uint8_t,15> wide{0x98,0,4, 0,0,0, 0,1,1, 0,2,2, 0,3,3};
    const VertexLayout indexed{0x600,2,(1<<21)|2};
    renderer.Clear({0,0,0,1});
    display.Submit(wide,indexed);
    Check(renderer.ReadRgba8() == flipped, "16-bit position index with 8-bit texture index");
    auto invalid = wide;
    invalid[12] = 1;
    bool outsideArray = false;
    try { display.Submit(invalid,indexed); }
    catch (const std::runtime_error& e) {
        outsideArray = std::string_view(e.what()).find("array 0 index 259") != std::string_view::npos;
    }
    Check(outsideArray, "Array view bypassed index bounds");
    std::vector<uint8_t> faces{0x90,0,6};
    for (int index : {1,0,2,0,2,3}) {
        const auto start = quad.begin()+3+16*index;
        faces.insert(faces.end(),start,start+16);
    }
    renderer.Clear({0,0,0,1});
    cp.Feed(faces);
    Check(renderer.ReadRgba8() == flipped, "Reused triangle edge changed interpolated attributes");

    // The opening transition uses BP 0x52 = 0x010263, scaled down here
    // from 640x480 -> 320x240 to an 8x8 source and one 4x4 RGBA8 tile.
    renderer.Clear({0,1,0,0});
    stream.clear();
    bp(0x4A001C07); bp(0x4B000008); bp(0x4D000002); bp(0x52010263);
    cp.Feed(stream);
    Check(copies == 1 && texture[0] == 255 && texture[1] == 0 && texture[32] == 255 && texture[33] == 0,
          "RGB8 EFB copy must write opaque AR/GB without presenting");
    Check(renderer.ReadRgba8()[1] == 255, "Non-clearing texture copy changed the EFB");
    renderer.Clear({0,0,0,1});
    cp.Feed(quad);
    Check(renderer.ReadRgba8()[1] == 255, "Same-address copy left a stale cached texture");
    stream.clear();
    bp(0x52010A63);
    cp.Feed(stream);
    Check(texture[32] == 255 && renderer.ReadRgba8()[1] == 0, "Texture clear happened before copy");
    renderer.Clear({1,0,0,1});
    const auto before = texture;
    stream.clear();
    bp(0x4B000009);
    cp.Feed(stream);
    bool outside = false;
    try { display.Submit(std::array<uint8_t,5>{0x61,0x52,1,0xA,0x63}, {}); }
    catch (const std::runtime_error&) { outside = true; }
    Check(outside && texture == before && renderer.ReadRgba8()[0] == 255, "Failed copy modified RAM or EFB");
    bool rejected = false;
    try { display.Submit(std::array<uint8_t,5>{0x61,0x52,0,0,0}, {}); }
    catch (const std::runtime_error&) { rejected = true; }
    Check(rejected && copies == 1, "Unsupported texture copy must fail");

    // Reuse the RGBA8 address for a single RGB565 tile. A texture copy
    // does not present a frame, and the next draw must see the new format.
    renderer.Clear({1,0,1,0});
    stream.clear();
    bp(0x4A000C03); bp(0x4B000008); bp(0x4D000001); bp(0x52010043);
    bp(0x88400C03);
    cp.Feed(stream);
    Check(copies == 1 && texture[0] == 0xF8 && texture[1] == 0x1F &&
          std::equal(texture.begin()+32,texture.end(),before.begin()+32),
          "RGB565 copy presented or overwrote the adjacent tile");
    Check(display.DescribeState().find("target=texture origin=(0,0) source=4x4 address=0x00000100 stride=32 half_scale=0")
          != std::string::npos, "Missing EFB copy diagnostics");
    renderer.Clear({0,0,0,1});
    cp.Feed(quad);
    const auto rgb565 = renderer.ReadRgba8();
    Check(rgb565[0] == 255 && rgb565[1] == 0 && rgb565[2] == 255,
          "GPU did not sample the new RGB565 copy");
    texture = before;
    stream.clear();
    bp(0x88600C03);
    cp.Feed(stream);

    // Output texture color and alpha directly, with blending disabled.
    const auto drawPixel = [&](uint32_t mode, uint32_t alphaTest, uint8_t alpha) {
        for (unsigned i = 0; i < 16; ++i) texture[2*i] = alpha;
        stream.clear();
        bp(0x00000011 | mode << 14);
        bp(0xC008FFF8); bp(0xC108FFC0);
        bp(0x41000018);
        bp(0xF3000000 | alphaTest);
        cp.Feed(stream);
        renderer.Clear({1,0,0,1});
        cp.Feed(quad);
        return renderer.ReadRgba8()[1];
    };
    // Patch Castle uses (alpha <= 128) AND ALWAYS.
    Check(drawPixel(0,0x3B0080,127) == 255 && drawPixel(0,0x3B0080,128) == 255 &&
          drawPixel(0,0x3B0080,129) == 0, "Patch Castle alpha threshold");
    // Bit 0, 1 and 2 correspond to inputs below, at and above the reference.
    for (unsigned comparison = 0; comparison < 8; ++comparison) {
        for (unsigned i = 0; i < 3; ++i) {
            const auto test = 0x380080 | (comparison << 16);
            Check(drawPixel(0,test,127+i) == ((comparison & (1u << i)) ? 255 : 0),
                  "GX alpha comparison function");
        }
    }
    // Compare against two different references and combine both predicates.
    for (unsigned op = 0; op < 4; ++op) {
        for (const uint8_t a : {32,64,128,192,224}) {
            const bool x = a > 64, y = a < 192;
            const bool pass[]{x && y, x || y, x != y, x == y};
            const auto test = (op << 22) | (1 << 19) | (4 << 16) | (192 << 8) | 64;
            Check(drawPixel(0,test,a) == (pass[op] ? 255 : 0), "GX alpha comparison logic");
        }
    }
    // The test quad winds clockwise in screen space. Both triangles must
    // disappear for CullAll, including any shadow geometry under a face.
    Check(drawPixel(1,0x3F0000,255) == 255 && drawPixel(2,0x3F0000,255) == 0 &&
          drawPixel(3,0x3F0000,255) == 0 && drawPixel(0,0x3F0000,255) == 255,
          "GX front/back/all culling or state restoration");

    // The prince's eye pass contains strips with GENMODE 0xC812. They
    // must still consume their vertices, but change no pixels.
    stream.clear();
    bp(0x0000C812);
    cp.Feed(stream);
    auto strip = quad;
    strip[0] = 0x98;
    renderer.Clear({1,0,0,1});
    const auto prior = renderer.ReadRgba8();
    const auto draws = cp.Stats().draws;
    cp.Feed(strip);
    Check(cp.Stats().draws == draws+1 && renderer.ReadRgba8() == prior, "CullAll strip wrote pixels");

    // Patch Castle scales the product of raster and texture alpha by 1/2.
    // The color combiner has an independent 1x scale.
    stream.clear();
    bp(0x00000011); bp(0x28000040); bp(0xC008F8AF); bp(0xC138F2F0);
    xf(0x100C,0xFFFFFFC0);
    cp.Feed(stream);
    cp.Feed(quad);
    const auto scaled = renderer.ReadRgba8();
    Check(scaled[1] == 255 && scaled[3] == 96, "TEV independent color and alpha scale");

    // Patch Castle's sign adds a lit highlight. Its effective color must
    // come from ambient + enabled lights, not the white material alone.
    stream.clear();
    bp(0x00000010); bp(0x28000000);
    bp(0xC008FFFA); bp(0xC108FFD0); bp(0x4100343D);
    reg(0x50,0xA00); reg(0x60,0); reg(0x70,(4<<10) | 8);
    xf(0x100C,0xFFFFFFFF); xf(0x100A,0x10203000);
    xf(0x100E,0x71E); xf(0x1010,0x71C);
    const auto number = [&](unsigned address, float value) { xf(address,std::bit_cast<uint32_t>(value)); };
    number(0x402,2); // Map a unit Z normal to +X, then normalize.
    for (unsigned i=0; i<3; ++i) {
        const auto light = 0x600 + i*16;
        xf(light+3,0x402010FF);
        number(light+4,1);
        number(light+7,i == 1 ? 2 : 1);
        number(light+10,i == 2 ? -1e10f : 1e10f); // Third light faces away.
    }
    const auto litStart = stream.size();
    stream.insert(stream.end(), {0xA0,0,4});
    for (auto v : {0,1,3,2}) {
        for (float value : {(v & 1) ? 2.f : -2.f, (v & 2) ? -1.f : 1.f, 0.f,0.f,1.f})
            word(std::bit_cast<uint32_t>(value));
    }
    renderer.Clear({0,0,0,1});
    cp.Feed(stream);
    const auto lit = renderer.ReadRgba8();
    // Below 128, the XF product uses (255 * accumulated light) >> 8.
    Check(lit[0] == 111 && lit[1] == 79 && lit[2] == 71 && lit[3] == 255,
          "XF light mask, transformed normal, attenuation or channel independence");
    const std::vector<uint8_t> face(stream.begin()+litStart,stream.end());
    stream.clear();
    xf(0x100E,0x702);
    cp.Feed(stream);
    cp.Feed(face);
    const auto sum = renderer.ReadRgba8();
    Check(sum[0] == 126 && sum[1] == 110 && sum[2] == 118, "Ambient-only additive layer");

    // Verify previous draws survive both a stream wrap and buffer growth.
    // A nonzero first vertex must not make the next draw reuse old geometry.
    renderer.Clear({0,0,0,1});
    GxDrawState state{};
    state.blend = 0x18;
    state.tev.stages[0] = {0x8FFFA,0x8FFD0,0,1};
    const auto triangle = [&](float x, float y, unsigned channel, unsigned count) {
        std::vector<ScreenVertex> data(count);
        for (unsigned i=0; i<3; ++i) {
            data[i].x = x + (i == 1);
            data[i].y = y - (i == 2);
            data[i].rgba[channel] = 255;
            data[i].rgba[3] = 255;
        }
        renderer.DrawTriangles(data,state);
    };
    triangle(-1,1,0,3);
    triangle(0,1,1,3);
    triangle(-1,0,2,32766);
    triangle(0,0,0,32769);
    const auto quadrants = renderer.ReadRgba8();
    Check(quadrants[68] == 255 && quadrants[101] == 255 &&
          quadrants[582] == 255 && quadrants[612] == 255, "Streamed vertex offsets, wrap or growth");
    // The last triangle should be rejected despite an otherwise identical state.
    triangle(-1,1,1,3);
    triangle(-1,1,2,3);
    state.tev.alphaTest = 0;
    triangle(-1,1,0,3);
    const auto ordered = renderer.ReadRgba8();
    Check(!ordered[68] && !ordered[69] && ordered[70] == 255, "Batch order or TEV boundary");
}
}

int main() {
    try { TestTextures(); TestDisplay(); }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
