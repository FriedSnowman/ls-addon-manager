#include "addon/screenshot.h"
#include "addon/place_shader.h"
#include <DirectXPackedVector.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace {
using namespace nr;
using Microsoft::WRL::ComPtr;
constexpr auto sdr = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr auto ten = DXGI_FORMAT_R10G10B10A2_UNORM;
constexpr auto fp = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DisplayHdr desktop{true, 203};

void Require(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

void Encodings() {
    const auto mixed = ResolveColors(DXGI_FORMAT_R16G16B16A16_TYPELESS, DXGI_FORMAT_R10G10B10A2_TYPELESS, 0, true, desktop);
    Require(mixed.input == FrameEncoding::ScRgb && mixed.output == FrameEncoding::Hdr10 && mixed.whiteNits == 203,
            "Mixed typeless views");
    Require(!ResolveColors(ten, ten, 0, false, desktop).NeedsConversion(), "SDR NIS on an HDR desktop");
    Require(!ResolveColors(ten, ten, 0, true, {false, 80}).NeedsConversion(), "10-bit on an SDR desktop");
    Require(!ResolveColors(fp, ten, 1, true, desktop).NeedsConversion(), "Manual SDR");
    const auto forced = ResolveColors(sdr, ten, 2, false, {false, 80});
    Require(!forced.UsesLight() && forced.output == FrameEncoding::Hdr10, "Forced HDR with an 8-bit source");
    Require(!ResolveColors(sdr, sdr, 2, true, desktop).NeedsConversion(), "8-bit copy bypass");
}

void Check(HRESULT hr) {
    if (FAILED(hr)) throw std::runtime_error("D3D11 HDR fixture failed");
}

// Run the production shader into real UNORM and FP16 destinations. A single
// pixel inside a larger texture exercises both viewport origin and bounds.
void Placement() {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                            &device, nullptr, &ctx));
    ComPtr<ID3DBlob> code, errors;
    const HRESULT compiled = D3DCompile(kPlaceShader, sizeof(kPlaceShader) - 1, nullptr, nullptr, nullptr,
                                        "CSPlace", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (errors) puts(static_cast<const char*>(errors->GetBufferPointer()));
    Check(compiled);
    ComPtr<ID3D11ComputeShader> shader;
    Check(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader));
    ctx->CSSetShader(shader.Get(), nullptr, 0);
    const auto place = [&](DXGI_FORMAT input, DXGI_FORMAT output, uint16_t value, bool hdrNis = true) {
        const PlaceConstants constants{1, 1, 1, 1, ResolveColors(input, output, 0, hdrNis, desktop)};
        D3D11_BUFFER_DESC b{};
        b.ByteWidth = sizeof(constants);
        b.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA data{&constants, 0, 0};
        ComPtr<ID3D11Buffer> cb;
        Check(device->CreateBuffer(&b, &data, &cb));
        ctx->CSSetConstantBuffers(0, 1, cb.GetAddressOf());
        D3D11_TEXTURE2D_DESC d{};
        d.Width = d.Height = d.ArraySize = d.MipLevels = d.SampleDesc.Count = 1;
        d.Format = fp;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        const uint16_t pixel[] = {value, value, value, 0x3c00};
        data = {pixel, sizeof(pixel), 0};
        ComPtr<ID3D11Texture2D> source, target, staging;
        Check(device->CreateTexture2D(&d, &data, &source));
        ComPtr<ID3D11ShaderResourceView> srv;
        Check(device->CreateShaderResourceView(source.Get(), nullptr, &srv));
        ctx->CSSetShaderResources(0, 1, srv.GetAddressOf());
        d.Width = d.Height = 3;
        d.Format = output;
        d.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        Check(device->CreateTexture2D(&d, nullptr, &target));
        ComPtr<ID3D11UnorderedAccessView> uav;
        Check(device->CreateUnorderedAccessView(target.Get(), nullptr, &uav));
        const float clear[] = {0, 0, 0, 1};
        ctx->ClearUnorderedAccessViewFloat(uav.Get(), clear);
        ctx->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
        ctx->Dispatch(1, 1, 1);
        ID3D11UnorderedAccessView* none = nullptr;
        ctx->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
        d.Usage = D3D11_USAGE_STAGING;
        d.BindFlags = 0;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Check(device->CreateTexture2D(&d, nullptr, &staging));
        ctx->CopyResource(staging.Get(), target.Get());
        D3D11_MAPPED_SUBRESOURCE result{};
        Check(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &result));
        const unsigned stride = output == fp ? 8 : 4;
        const auto* bytes = static_cast<const unsigned char*>(result.pData);
        uint64_t center = 0;
        std::memcpy(&center, bytes + result.RowPitch + stride, stride);
        const uint64_t clearPixel = output == fp ? 0x3c00000000000000ull : output == ten ? 0xc0000000u : 0xff000000u;
        bool borders = true;
        for (unsigned y = 0; y < 3; ++y)
            for (unsigned x = 0; x < 3; ++x)
                if (x != 1 || y != 1)
                    borders &= !std::memcmp(&clearPixel, bytes + y * result.RowPitch + x * stride, stride);
        ctx->Unmap(staging.Get(), 0);
        Require(borders, "Changed viewport borders");
        if (output == fp) return DirectX::PackedVector::XMConvertHalfToFloat(uint16_t(center));
        return output == ten ? float(center & 1023) / 1023 : float(center & 255) / 255;
    };
    Require(std::abs(place(fp, ten, 0x3c00) - .58069f) < .001f, "203 nits clipped or written without PQ");
    Require(std::abs(place(fp, sdr, 0x3c00) - 233.f / 255) < .001f, "SDR and screenshot curves differ");
    Require(std::abs(place(fp, ten, 0x3c00, false) - .915f) < .001f, "10-bit SDR treated as PQ");
    Require(std::abs(place(ten, fp, 0x3c00) - 203.f / 80) < .002f, "HDR light lost reference white");
    Require(std::abs(place(sdr, fp, 0x3800) - .214041f * 203 / 80) < .001f, "sRGB mid-grey not linearized");
    Require(std::abs(place(sdr, ten, 0x3c00) - .58069f) < .001f, "SDR white into HDR10");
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
        Encodings();
        Placement();
        puts("PASS input and output encodings, WARP placement and viewport borders");
        Screenshots();
        puts("PASS scRGB and HDR10 screenshot white and highlights");
        return 0;
    } catch (const std::exception& error) {
        fprintf(stderr, "HDR TEST FAILED: %s\n", error.what());
        return 1;
    }
}
