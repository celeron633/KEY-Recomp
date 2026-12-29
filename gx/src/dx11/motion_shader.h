// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace key::gx::dx11 {
// Both consumers use the same coverage test and current-to-previous UV convention.
inline constexpr char motionShader[] = R"(
Texture2D<float4> singleMotion : register(t4);
Texture2DMS<float4,4> multiMotion : register(t5);
Texture2D<uint> validGroups : register(t6);

float3 GeometryMotion(int2 p, bool msaa) {
    float3 m;
    if (msaa) {
        m = multiMotion.Load(p,0).xyz;
        float2 sum = m.xy;
        [unroll] for (int i=1; i<4; ++i) {
            float3 other = multiMotion.Load(p,i).xyz;
            if (other.z != m.z) return 0;
            sum += other.xy;
        }
        m.xy = sum * .25;
    } else {
        m = singleMotion[p].xyz;
    }
    if (m.z == 0 || !validGroups[int2(m.z,0)]) return 0;
    return m;
}
)";

inline constexpr char motionDebugShader[] = R"(
RWTexture2D<unorm float4> debugImage : register(u0);
[numthreads(8,8,1)]
void Visualize(uint3 tid : SV_DispatchThreadID) {
    uint w,h,sw,sh;
    debugImage.GetDimensions(w,h);
    if (tid.x >= w || tid.y >= h) return;
#if MSAA
    uint samples;
    multiMotion.GetDimensions(sw,sh,samples);
#else
    singleMotion.GetDimensions(sw,sh);
#endif
    int2 p = int2((tid.xy + 0.5) * float2(sw,sh) / float2(w,h));
    float3 m = GeometryMotion(p, MSAA != 0);
    // Show the direction of travel, opposite the reprojection vector.
    float2 delta = -m.xy * float2(sw,sh) / EFB_SCALE;
    float2 signedSpeed = delta / (2 + abs(delta));
    float3 rgb = 0.5 + 0.5 * float3(signedSpeed, -0.5*(signedSpeed.x + signedSpeed.y));
    debugImage[tid.xy] = float4(m.z == 0 ? float3(8,12,32)/255.0 : rgb, 1);
}
)";
}
