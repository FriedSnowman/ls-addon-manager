#pragma once
#include "addon/hdr.h"
#include "engine/hdr_hlsl.h"

namespace nr {
struct PlaceConstants {
    uint32_t x, y, width, height;
    FrameColors colors;
    uint32_t padding = 0;
};
static_assert(sizeof(PlaceConstants) == 32);

// The engine returns relative linear light for both HDR inputs. SDR comes
// back as sRGB, with code 1 at the desktop's SDR white. SDR to SDR uses Copy.
inline constexpr char kPlaceShader[] = NR_HDR_HLSL R"HLSL(
Texture2D<float4> Picture : register(t0);
RWTexture2D<float4> Output : register(u0);
cbuffer Place : register(b0) {
    uint2 offset, extent;
    uint inputEncoding, outputEncoding;
    float whiteNits;
};
[numthreads(8,8,1)]
void CSPlace(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= extent)) return;
    float4 pixel = Picture.Load(int3(id.xy, 0));
    if (inputEncoding == 0) pixel.rgb = SrgbToLinear(saturate(pixel.rgb));
    if (outputEncoding == 0) pixel.rgb = LightToSdr(pixel.rgb);
    else pixel.rgb = FromLight(pixel.rgb, outputEncoding, whiteNits);
    Output[offset + id.xy] = pixel;
}
)HLSL";
} // namespace nr
