// API 1.3. A verified real capture, never an interpolated/presented frame.
#pragma once
#include <cstdint>
enum class EamFrameEncoding : uint32_t { Sdr709 = 0, ScRgb = 1 };
enum class EamFrameSupport : uint32_t {
    Waiting, Ready, UnsupportedCapture, UnsupportedFrameGeneration,
    UnsupportedScaler, UnrecognizedShader, UnsupportedTexture, SettingsChanging, UnsupportedRuntime,
    HookUnavailable, CallbackFailed, UnsupportedWindows
};
struct EamRealFrame {
    uint32_t size = sizeof(EamRealFrame);
    void* context = nullptr;       // ID3D11DeviceContext*, borrowed for this call
    void* original = nullptr;      // ID3D11Texture2D*, read-only, unenhanced
    void* output = nullptr;        // owned texture, prefilled only for SetRealFrameCallback
    uint32_t width = 0, height = 0;
    EamFrameEncoding encoding = EamFrameEncoding::Sdr709;
    uint64_t sequence = 0, epoch = 0;
};
// Render-thread callback. Queue GPU completion on context before returning true.
// Restore modified D3D11 state. False/fault preserves the original only when processing
// is not required (API 1.4 RequireRealFrameProcessing); otherwise capture pauses.
// Sequence counts admissions, not presents. Epoch changes with settings/device/size.
using EamRealFrameCallback = bool(*)(const EamRealFrame&, void*);

// API 1.5 opt-in writer. Output starts undefined. On success either write it
// completely, explicitly keep the original, or finish directly in the offered
// LSFG 3 history UAV. History aliases original, so finish reading first. Never
// modify a WGC surface. A writer must commit history only as its final step.
enum class EamFrameDestination : uint32_t { Output, Original, History };
struct EamFrameWrite {
    void* historyUav = nullptr; // borrowed ID3D11UnorderedAccessView*, null outside private LSFG 3 history
    EamFrameDestination destination = EamFrameDestination::Output;
};
using EamRealFrameWriter = bool(*)(const EamRealFrame&, EamFrameWrite&, void*);
