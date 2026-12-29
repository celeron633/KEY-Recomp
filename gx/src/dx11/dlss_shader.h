// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace key::gx::dx11 {
inline constexpr char dlssShader[] = R"(
Texture2D<float4> efb : register(t0);
Texture2D<float> z : register(t1);
Texture2DMS<float,4> z4 : register(t2);
Texture2D<float> history : register(t3);
SamplerState linearClamp : register(s0);
RWTexture2D<unorm float4> color : register(u0);
RWTexture2D<float> depth : register(u1);
RWTexture2D<float2> motion : register(u2);
RWTexture2D<float> luma : register(u3);
cbuffer Frame : register(b0) {
    float2 jitter;
    uint samples;
    uint reset;
};

// Keep subpixel detail for reconstruction, but prefilter large reductions
// (e.g. a 4x EFB in the default 960x540 window).
float3 SampleColor(float2 uv, float2 size, uint2 taps) {
    float3 sum = 0;
    for (uint y=0; y<taps.y; ++y)
        for (uint x=0; x<taps.x; ++x) {
            float2 offset = ((float2(x,y)+0.5)/taps - 0.5)/size;
            sum += efb.SampleLevel(linearClamp,uv+offset,0).rgb;
        }
    return sum / (taps.x*taps.y);
}

// Match unjittered 8x8 blocks against the previous frame. One thread per
// candidate, with a coarse search followed by a one-pixel refinement.
groupshared float reference[16];
groupshared float errors[25];
groupshared int2 best;
[numthreads(8,8,1)]
void Prepare(uint3 tid : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    uint w,h,sw,sh;
    color.GetDimensions(w,h);
    efb.GetDimensions(sw,sh);
    int2 size = int2(w,h);
    int2 p = tid.xy;
    int2 origin = p & ~7;
    float2 uv = (p + 0.5) / size;
    uint2 taps = clamp(uint2(ceil(float2(sw,sh)/(2*size))),1,4);
    float brightness = dot(SampleColor(uv,size,taps),float3(.299,.587,.114));
    if (!(p.x & 1) && !(p.y & 1)) reference[(p.y&7)*2 + (p.x&7)/2] = brightness;
    if (lane == 0) best = 0;
    GroupMemoryBarrierWithGroupSync();
    if (!reset) {
        for (int step = 4; step >= 1; step /= 4) {
            if (lane < 25) {
                int2 delta = best + (int2(lane%5,lane/5)-2)*step;
                float error = 0.002 * dot(float2(delta),float2(delta));
                [unroll] for (int i=0; i<16; ++i) {
                    int2 q = origin + 2*int2(i%4,i/4) + delta;
                    error += abs(reference[i] - history[clamp(q,0,size-1)]);
                }
                errors[lane] = error;
            }
            GroupMemoryBarrierWithGroupSync();
            if (lane == 0) {
                int winner = 12;
                for (int i=0; i<25; ++i)
                    if (errors[i] < errors[winner]) winner = i;
                best += (int2(winner%5,winner/5)-2)*step;
                if (step == 1 && errors[winner] > 1.6) best = 0;
            }
            GroupMemoryBarrierWithGroupSync();
        }
    }
    // Partial groups must participate in all barriers before exiting.
    if (any(p >= size)) return;
    luma[p] = brightness;
    float2 sampleUV = uv + jitter / size;
    color[p] = float4(SampleColor(sampleUV,size,taps),1);
    int2 src = min(int2(sampleUV * float2(sw,sh)),int2(sw,sh)-1);
    float2 velocity = best;
#if GEOMETRY_MOTION
    float3 geometric = GeometryMotion(src, samples == 4);
    if (!reset && geometric.z > 0) velocity = geometric.xy * size;
#endif
    motion[p] = velocity;
    float d = 1;
    if (samples == 4) {
        [unroll] for (int i=0;i<4;++i) d = min(d,z4.Load(src,i));
    } else {
        d = z[src];
    }
    depth[p] = d;
}
)";
}
