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
float4 Modulate(Vertex v) : SV_TARGET {
    int4 r[4] = {TevUnits(regs[0]), TevUnits(regs[1]), TevUnits(regs[2]), TevUnits(regs[3])};
    [unroll] for (uint i = 0; i < TEV_LIMIT; ++i) {
        uint4 op = stages[i];
        [branch] if (!op.w) break;
        float3 coord = v.stq[i];
        float2 uv = coord.z == 0 ? coord.xy : coord.xy / coord.z;
        float4 tex = images[i].SampleLevel(filters[i], uv, 0);
        int4 value = Combine(op, TevUnits(konst[i]), r, TevUnits(SwapChannels(tex, (op.y>>2)&3)),
                             TevUnits(SwapChannels(v.color, op.y&3)));
        r[op.x>>22].rgb = value.rgb;
        r[op.y>>22].a = value.a;
    }
    int4 outputColor = r[0] & 255;
    if (!PassesAlphaTest(outputColor.a)) discard;
    return float4(outputColor) / 255.0;
}
)";
}
