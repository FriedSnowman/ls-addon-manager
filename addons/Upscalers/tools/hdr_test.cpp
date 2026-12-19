#include "addon/screenshot.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
void Require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

void Screenshots() {
    // White at 80 nits. The GPU's logarithmic shoulder maps 1x and 4x
    // white to distinct SDR values. An exponential curve loses the latter.
    const uint16_t fp16[] = {0,0,0,0, 0x3c00,0x3c00,0x3c00,0, 0x4400,0x4400,0x4400,0};
    unsigned char bytes[12]{};
    Require(nr::screenshot::ToBgra8Sdr(DXGI_FORMAT_R16G16B16A16_FLOAT, fp16, 3, 1, 80, bytes),
            "scRGB screenshot conversion failed");
    Require(bytes[0] == 0 && bytes[4] == 233 && bytes[8] == 242 && bytes[11] == 255,
            "scRGB screenshot disagrees with the shader's SDR view");
    // 203 nits in full-range ST 2084 rounds to 594/1023.
    const uint32_t pq = 594u * (1u + (1u << 10) + (1u << 20));
    Require(nr::screenshot::ToBgra8Sdr(DXGI_FORMAT_R10G10B10A2_UNORM, &pq, 1, 2, 203, bytes),
            "PQ screenshot conversion failed");
    Require(bytes[0] == 233 && bytes[1] == 233 && bytes[2] == 233 && bytes[3] == 255,
            "PQ reference white differs from scRGB");
}
}

int main() {
    try {
        Screenshots();
        puts("PASS scRGB and HDR10 screenshot white and highlights");
        return 0;
    } catch (const std::exception& error) {
        fprintf(stderr, "HDR TEST FAILED: %s\n", error.what());
        return 1;
    }
}
