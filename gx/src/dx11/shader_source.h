// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace key::gx::dx11 {
inline constexpr char shader[] = R"(
struct Vertex { float4 pos : SV_POSITION; float4 color : COLOR0; float3 stq[8] : TEXCOORD0; };
Vertex VS(float2 pos : POSITION, float4 color : COLOR0, float3 stq[8] : TEXCOORD0, float z : DEPTH) {
    Vertex v;
    v.pos = float4(pos, z, 1);
    v.color = color;
    v.stq = stq;
    return v;
}
float4 PS(Vertex v) : SV_TARGET { return v.color; }
Texture2D images[8] : register(t0);
RWTexture2D<unorm float4> outputImage : register(u0);
[numthreads(8,8,1)]
void CopyOpaque(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    uint2 p = id.xy;
    uint sw, sh;
    images[0].GetDimensions(sw, sh);
    float3 rgb;
    if (sw == w) {
        rgb = images[0][p].rgb;
    } else {
        // Match TextureCopy::WriteColor's integer 2x2 box and tie rounding.
        uint3 sum = 2;
        [unroll] for (uint i=0; i<4; ++i)
            sum += uint3(round(images[0][2*p+uint2(i&1,i>>1)].rgb * 255));
        rgb = float3(sum >> 2) / 255;
    }
    outputImage[p] = float4(rgb, 1);
}
SamplerState filters[8] : register(s0);

// A native texel covers an integral square of resolved EFB pixels. Round
// here, before GX's optional half-size copy, just like synchronous readback.
[numthreads(8,8,1)]
void Downsample(uint3 id : SV_DispatchThreadID) {
    uint w, h, sw, sh;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    images[0].GetDimensions(sw, sh);
    uint scale = sw / w;
    uint count = scale * scale;
    uint4 sum = count / 2;
    for (uint y = 0; y < scale; ++y)
        for (uint x = 0; x < scale; ++x)
            sum += uint4(round(images[0][id.xy * scale + uint2(x,y)] * 255));
    outputImage[id.xy] = float4(sum / count) / 255;
}

float3 DisplayRgb(float2 uv) {
    return images[0].SampleLevel(filters[0], uv, 0).rgb;
}

[numthreads(8,8,1)]
void Resample(uint3 id : SV_DispatchThreadID) {
    uint w, h, sw, sh;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    images[0].GetDimensions(sw, sh);
    // Spread bilinear taps across the footprint when reducing large images.
    uint2 taps = clamp(uint2(ceil(float2(sw,sh) / (2 * float2(w,h)))), 1, 4);
    float3 sum = 0;
    for (uint y = 0; y < taps.y; ++y)
        for (uint x = 0; x < taps.x; ++x)
            sum += DisplayRgb((id.xy + (float2(x,y) + 0.5) / taps) / float2(w,h));
    outputImage[id.xy] = float4(sum / (taps.x * taps.y), 1);
}

float Luma(float3 rgb) { return dot(rgb, float3(0.299, 0.587, 0.114)); }

// Directional FXAA operates in output pixels, before the menu is drawn.
[numthreads(8,8,1)]
void Fxaa(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    float2 pixel = 1.0 / float2(w,h);
    float2 uv = (id.xy + 0.5) * pixel;
    float3 rgb = images[0][id.xy].rgb;
    float nw = Luma(DisplayRgb(uv - pixel));
    float se = Luma(DisplayRgb(uv + pixel));
    float ne = Luma(DisplayRgb(uv + pixel * float2(1,-1)));
    float sw = Luma(DisplayRgb(uv + pixel * float2(-1,1)));
    float low = min(Luma(rgb), min(min(nw,ne), min(sw,se)));
    float high = max(Luma(rgb), max(max(nw,ne), max(sw,se)));
    if (high - low >= max(0.03125, high * 0.125)) {
        float2 dir = float2((sw + se) - (nw + ne), (nw + sw) - (ne + se));
        float reduction = max((nw + ne + sw + se) / 32, 1.0 / 128);
        dir = clamp(dir / (min(abs(dir.x), abs(dir.y)) + reduction), -8, 8) * pixel;
        float3 inner = (DisplayRgb(uv - dir/6) + DisplayRgb(uv + dir/6)) * 0.5;
        float3 outer = inner * 0.5 + (DisplayRgb(uv - dir/2) + DisplayRgb(uv + dir/2)) * 0.25;
        rgb = Luma(outer) < low || Luma(outer) > high ? inner : outer;
    }
    outputImage[id.xy] = float4(rgb, 1);
}

cbuffer Tev : register(b0) {
    float4 regs[4];
    float4 konst[8];
    uint4 stages[8];
    uint alphaTest;
    uint swapTables;
};
bool CompareAlpha(uint a, uint refValue, uint func) {
    switch (func) {
    case 0: return false;
    case 1: return a < refValue;
    case 2: return a == refValue;
    case 3: return a <= refValue;
    case 4: return a > refValue;
    case 5: return a != refValue;
    case 6: return a >= refValue;
    default: return true;
    }
}
bool PassesAlphaTest(uint a) {
    bool first = CompareAlpha(a, alphaTest & 255, (alphaTest >> 16) & 7);
    bool second = CompareAlpha(a, (alphaTest >> 8) & 255, (alphaTest >> 19) & 7);
    switch (alphaTest >> 22) {
    case 0: return first && second;
    case 1: return first || second;
    case 2: return first != second;
    default: return first == second;
    }
}
float4 SwapChannels(float4 value, uint table) {
    uint map = (swapTables >> (8 * table)) & 255;
    [branch] if (map == 0xE4) return value;
    return float4(value[map & 3], value[(map >> 2) & 3], value[(map >> 4) & 3], value[map >> 6]);
}
int3 Color(uint sel, int4 r[4], int4 tex, int4 ras, int4 k) {
    if (sel < 8) {
        int4 val = r[sel>>1];
        return (sel & 1) ? val.aaa : val.rgb;
    }
    if (sel == 8) return tex.rgb;
    if (sel == 9) return tex.aaa;
    if (sel == 10) return ras.rgb;
    if (sel == 11) return ras.aaa;
    if (sel == 12) return 255;
    if (sel == 13) return 128;
    if (sel == 14) return k.rgb;
    return 0;
}
int Alpha(uint sel, int4 r[4], int4 tex, int4 ras, int4 k) {
    if (sel < 4) return r[sel].a;
    if (sel == 4) return tex.a;
    if (sel == 5) return ras.a;
    if (sel == 6) return k.a;
    return 0;
}
int4 Input(uint rgb, uint a, int4 r[4], int4 tex, int4 ras, int4 k) {
    return int4(Color(rgb & 15, r, tex, ras, k), Alpha(a & 7, r, tex, ras, k));
}
int4 TevUnits(float4 value) {
    return int4(round(value * 255.0));
}
int4 Combine(uint4 op, int4 k, int4 r[4], int4 tex, int4 ras) {
    uint c = op.x, a = op.y;
    // A, B, C read the low byte. D preserves signed intermediate results.
    int4 src = Input(c>>12, a>>13, r, tex, ras, k) & 255;
    int4 dst = Input(c>>8, a>>10, r, tex, ras, k) & 255;
    int4 weight = Input(c>>4, a>>7, r, tex, ras, k) & 255;
    int4 add = Input(c, a>>4, r, tex, ras, k);
    int4 flags = int4(op.xxxy >> 16);
    int4 bias = ((flags & 1) - ((flags >> 1) & 1)) * 128;
    int4 sub = (flags >> 2) & 1;
    int4 scale = (flags >> 4) & 3;
    int4 factor = 1 << (scale == 3 ? 0 : scale);
    // Promote C to [0,256] and scale before rounding the interpolation.
    int4 mix = src * 256 + (dst - src) * (weight + (weight >> 7));
    int4 rounded = (mix * factor + (scale == 3 ? 0 : 128 - sub)) >> 8;
    int4 value = (add + bias) * factor + (sub ? -rounded : rounded);
    value = scale == 3 ? value >> 1 : value;
    return (flags & 8) ? clamp(value, 0, 255) : clamp(value, -1024, 1023);
}
#if INDIRECT
Texture2D offsetMaps[4] : register(t8);
SamplerState offsetFilters[4] : register(s8);
cbuffer Indirect : register(b1) {
    uint4 indStages[8];
    uint4 sources[4];
    int4 indMatrices[6];
    uint4 coordScales[2];
};
int WrapCoord(int value, uint mode) {
    if (mode == 0) return value;
    // Codes 1..5 wrap at 256..16 texels. Each texel has 7 fraction bits.
    return mode >= 6 ? 0 : value & ((65536 >> mode) - 1);
}
int2 Translation(uint cmd, int3 data, int2 base) {
    uint index = (cmd >> 9) & 3;
    if (!index) return 0;
    uint format = (cmd >> 2) & 3;
    int3 bias = int3(cmd >> 4, cmd >> 5, cmd >> 6) & 1;
    int3 delta = format == 0 ? data - 128 * bias : (data >> (format + 2)) + bias;
    int4 s = indMatrices[2*index-2], t = indMatrices[2*index-1];
    uint mode = (cmd >> 11) & 3;
    int2 offset;
    if (mode == 0) {
        int3 u = delta * s.xyz, v = delta * t.xyz;
        offset = int2(u.x+u.y+u.z, v.x+v.y+v.z) >> 3;
    } else {
        offset = (base * (mode == 1 ? delta.x : delta.y)) >> 8;
    }
    if (s.w >= 0) return offset >> s.w;
    return s.w <= -24 ? 0 : offset << (-s.w);
}
#endif
float4 Modulate(Vertex v) : SV_TARGET {
    int4 r[4] = {TevUnits(regs[0]), TevUnits(regs[1]), TevUnits(regs[2]), TevUnits(regs[3])};
#if INDIRECT
    // Work in GX texel units until the final lookup. A generator can feed
    // maps of different dimensions, including maps used only for offsets.
    int2 baseCoords[8];
    [unroll] for (uint g=0; g<8; ++g) {
        float3 stq = v.stq[g];
        float2 uv = stq.z == 0 ? stq.xy : stq.xy / stq.z;
        uint packed = coordScales[g/4][g%4];
        baseCoords[g] = int2(uv * (uint2(packed & 65535, packed >> 16) + 1) * 128);
    }
    int3 offsets[4];
    [unroll] for (uint j=0; j<4; ++j) {
        uint4 src = sources[j];
        offsets[j] = 0;
        [branch] if (src.z) {
            int2 ij = baseCoords[src.x] >> uint2(src.y & 15, src.y >> 4);
            float2 uv = float2(ij) / (128.0 * src.zw);
            offsets[j] = TevUnits(offsetMaps[j].SampleLevel(offsetFilters[j],uv,0)).abg;
        }
    }
    int2 previous = 0;
    int bump = 0;
#endif
    [unroll] for (uint i = 0; i < TEV_LIMIT; ++i) {
        uint4 op = stages[i];
        [branch] if (!op.w) break;
        float4 raster = v.color;
#if INDIRECT
        uint4 stage = indStages[i];
        uint cmd = stage.x, refIndex = cmd & 3;
        int2 base = baseCoords[op.z];
        int2 ij = int2(WrapCoord(base.x,(cmd >> 13) & 7),WrapCoord(base.y,(cmd >> 16) & 7));
        if (sources[refIndex].z) {
            int3 data = offsets[refIndex];
            ij += Translation(cmd,data,base);
            uint component = (cmd >> 7) & 3;
            if (component) {
                uint fmt = (cmd >> 2) & 3;
                bump = (data[component-1] << (fmt ? 6-fmt : 0)) & 248;
            }
        }
        if (cmd & 0x100000) ij += previous;
        previous = (ij << 8) >> 8; // Signed 24-bit TEV coordinates.
        float2 uv = float2(previous) / (128.0 * stage.zw);
        if (stage.y == 5) raster = bump / 255.0;
        if (stage.y == 6) raster = (bump | (bump >> 5)) / 255.0;
        if (stage.y == 7) raster = 0;
#else
        float3 coord = v.stq[i];
        float2 uv = coord.z == 0 ? coord.xy : coord.xy / coord.z;
#endif
        float4 tex = images[i].SampleLevel(filters[i], uv, 0);
        int4 value = Combine(op, TevUnits(konst[i]), r, TevUnits(SwapChannels(tex, (op.y>>2)&3)),
                             TevUnits(SwapChannels(raster, op.y&3)));
        r[op.x>>22].rgb = value.rgb;
        r[op.y>>22].a = value.a;
    }
    int4 outputColor = r[0] & 255;
    if (!PassesAlphaTest(outputColor.a)) discard;
    return float4(outputColor) / 255.0;
}
)";
}
