// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace key::gx::dx11 {
inline constexpr char computeShader[] = R"(
Texture2D inputImage : register(t0);
Texture2D previousImage : register(t1);
SamplerState linearClamp : register(s0);
SamplerState linearWrap : register(s1);
RWTexture2D<unorm float4> outputImage : register(u0);
[numthreads(8,8,1)]
void TileBackground(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    float2 uv = (float2(id.xy) + .5 - float2(w,h) * .5) * (2.0 / h);
    outputImage[id.xy] = float4(inputImage.SampleLevel(linearWrap, uv, 0).rgb, 1);
}

[numthreads(8,8,1)]
void CopyOpaque(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    uint2 p = id.xy;
    uint sw, sh;
    inputImage.GetDimensions(sw, sh);
    float3 rgb;
    if (sw == w) {
        rgb = inputImage[p].rgb;
    } else {
        // Match TextureCopy::WriteColor's integer 2x2 box and tie rounding.
        uint3 sum = 2;
        [unroll] for (uint i=0; i<4; ++i)
            sum += uint3(round(inputImage[2*p+uint2(i&1,i>>1)].rgb * 255));
        rgb = float3(sum >> 2) / 255;
    }
    outputImage[p] = float4(rgb, 1);
}

// The packed half-size RGBA8 copy replaces a prefix of the full image's
// 4x4 tile stream. Each full tile row consumes two half-width tile rows.
[numthreads(8,8,1)]
void ComposePrefix(uint3 id : SV_DispatchThreadID) {
    uint w, h, sw, sh;
    outputImage.GetDimensions(w, h);
    inputImage.GetDimensions(sw, sh);
    uint2 p = id.xy;
    if (p.x >= w || p.y >= h) return;
    uint row = (p.y >> 2) * 2 + (p.x >= sw ? 1 : 0);
    uint2 src = uint2(p.x >= sw ? p.x - sw : p.x, row * 4 + (p.y & 3));
    if (src.y < sh) outputImage[p] = inputImage[src];
    else outputImage[p] = previousImage[p];
}

// A native texel covers an integral square of resolved EFB pixels. Round
// here, before GX's optional half-size copy, just like synchronous readback.
[numthreads(8,8,1)]
void Downsample(uint3 id : SV_DispatchThreadID) {
    uint w, h, sw, sh;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    inputImage.GetDimensions(sw, sh);
    uint scale = sw / w;
    uint count = scale * scale;
    uint4 sum = count / 2;
    for (uint y = 0; y < scale; ++y)
        for (uint x = 0; x < scale; ++x)
            sum += uint4(round(inputImage[id.xy * scale + uint2(x,y)] * 255));
    outputImage[id.xy] = float4(sum / count) / 255;
}

float3 DisplayRgb(float2 uv) {
    return inputImage.SampleLevel(linearClamp, uv, 0).rgb;
}

[numthreads(8,8,1)]
void Resample(uint3 id : SV_DispatchThreadID) {
    uint w, h, sw, sh;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    inputImage.GetDimensions(sw, sh);
    // Spread bilinear taps across the footprint when reducing large images.
    uint2 taps = clamp(uint2(ceil(float2(sw,sh) / (2 * float2(w,h)))), 1, 4);
    float3 sum = 0;
    for (uint y = 0; y < taps.y; ++y)
        for (uint x = 0; x < taps.x; ++x)
            sum += DisplayRgb((id.xy + (float2(x,y) + 0.5) / taps) / float2(w,h));
    outputImage[id.xy] = float4(sum / (taps.x * taps.y), 1);
}

float Luma(float3 rgb) { return dot(rgb, float3(0.299, 0.587, 0.114)); }

// Directional FXAA operates before optional FSR 1 and the menu.
[numthreads(8,8,1)]
void Fxaa(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    outputImage.GetDimensions(w, h);
    if (id.x >= w || id.y >= h) return;
    float2 pixel = 1.0 / float2(w,h);
    float2 uv = (id.xy + 0.5) * pixel;
    float3 rgb = inputImage[id.xy].rgb;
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
)";
}
