// What a frame holds (SDR, scRGB or HDR10) and the display's SDR white, for the passes that work on an SDR view of it (engine/hdr_hlsl.h).
#pragma once
#include <d3d11.h>
#include <dxgi.h>
#include <cstdint>

namespace nr {

enum class FrameEncoding : uint32_t { Sdr = 0, ScRgb = 1, Hdr10 = 2 };

// Windows' HDR state for the display a swap chain is on (or, without one, any display of the device's graphics card): whether it runs in
// HDR, and the SDR white it uses (Settings > Display > HDR > SDR content brightness), in nits (80, scRGB's 1.0, on a display in SDR). Read at
// most every two seconds.
struct DisplayHdr { bool hdr = false; float whiteNits = 200.0f; };
DisplayHdr QueryDisplayHdr(IDXGISwapChain* chain, ID3D11Device* device);

struct FrameColors {
    FrameEncoding input = FrameEncoding::Sdr;
    FrameEncoding output = FrameEncoding::Sdr;
    float whiteNits = 80;

    bool UsesLight() const { return input != FrameEncoding::Sdr; }
    bool NeedsConversion() const { return UsesLight() || output != FrameEncoding::Sdr; }
};

// Resolve both ends of one NIS dispatch from the same settings and display snapshot.
FrameColors ResolveColors(DXGI_FORMAT input, DXGI_FORMAT output, int setting, bool hdrNis, DisplayHdr display);
const char* EncodingName(FrameEncoding e);

} // namespace nr
