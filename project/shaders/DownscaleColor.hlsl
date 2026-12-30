// Box-averages the full-resolution colour texture to the working resolution
// and writes level 0 of the luma pyramid at that same working size.
#include "Common.hlsli"

cbuffer Constants : register(b0)
{
    uint2 g_DstSize;
    uint2 g_SrcSize;
};

Texture2D<float4>   g_SrcColor : register(t0);
RWTexture2D<float4> g_DstColor : register(u0);
RWTexture2D<float>  g_DstLuma  : register(u1);

[numthreads(8, 8, 1)]
void CS_DownscaleColor(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_DstSize.x || id.y >= g_DstSize.y)
        return;

    uint x0 = (id.x * g_SrcSize.x) / g_DstSize.x;
    uint x1 = max(x0 + 1u, ((id.x + 1u) * g_SrcSize.x) / g_DstSize.x);
    uint y0 = (id.y * g_SrcSize.y) / g_DstSize.y;
    uint y1 = max(y0 + 1u, ((id.y + 1u) * g_SrcSize.y) / g_DstSize.y);

    float3 sum = float3(0.0, 0.0, 0.0);
    uint count = 0u;
    for (uint y = y0; y < y1; ++y)
    {
        for (uint x = x0; x < x1; ++x)
        {
            sum += g_SrcColor[uint2(x, y)].rgb;
            count += 1u;
        }
    }
    float3 rgb = sum / float(count);
    g_DstColor[id.xy] = float4(rgb, 1.0);
    g_DstLuma[id.xy] = dot(rgb, kLumaWeights);
}
