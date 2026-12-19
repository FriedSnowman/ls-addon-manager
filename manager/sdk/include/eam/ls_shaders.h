#pragma once
#include "shader_identity.h"

// SHA-256 of the compute shaders observed on the verified WGC paths. Resource
// numbers are for trace comparison only. Match the actual D3D11 shader object.
namespace eam::ls {
constexpr ShaderSha256 Digest(const char (&hex)[65]) {
    auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    ShaderSha256 result{};
    for (size_t i = 0; i < result.size(); ++i)
        result[i] = static_cast<uint8_t>(digit(hex[i * 2]) * 16 + digit(hex[i * 2 + 1]));
    return result;
}

// LS 3.2.2 and 3.3 share resources 245, 246, 249 and 254.
inline constexpr auto Nis = Digest("fc8f0300fec6f80250b8ec605265ba91c80f1d897fe799004f2cb95e14ca3d02");
inline constexpr auto NisHdr = Digest("706e76dcb5b725b0dc3c0368fac0135e2fffab60357277ddfe05c37c0ade657a");
inline constexpr auto Copy = Digest("14e1e62485505bced3d2d9946fc591255ee43b49927f50b4153fe56cc0242ce8");
inline constexpr auto Lsfg3Capture = Digest("214a8ad496c0ffff58e9739d4be085a450d82eaaf23e2ad21dea8b251872880f");
// LS 3.3 resource 401 builds both colour history and the analysis pyramid.
inline constexpr auto Lsfg4Capture = Digest("55b499cf673031430f53e05bffc54c0b6cff47bc14161e47b4c86c3f2f509652");
}
