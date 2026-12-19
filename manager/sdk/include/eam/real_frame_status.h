#pragma once
#include "real_frame.h"
#include <string_view>

// The same ApplySettings values mean different things in the two native DLLs.
// Only select a layout after checking the original DLL's complete digest.
enum class EamLsRuntime { Unknown, V322, V330 };
inline constexpr char EamSupportedLsVersion[] = "3.3.0.0";
inline constexpr char EamSupportedLsSha256[] = "91bf76c28891de37b93ebf34c21b4f195da518a0a6f69e9f5dd642e04bb0d540";
inline constexpr char EamLs322Sha256[] = "626b196d799606cd4250b7b29e04228692ab70cf56a5d1bbb56d748c8219f0eb";

inline constexpr EamLsRuntime EamIdentifyLs(std::string_view hash) {
    if (hash == EamSupportedLsSha256) return EamLsRuntime::V330;
    if (hash == EamLs322Sha256) return EamLsRuntime::V322;
    return EamLsRuntime::Unknown;
}

enum class EamLsCapture { Other, Wgc, Dxgi };
enum class EamLsFg { Other, Off, Lsfg3, Lsfg4 };

inline constexpr EamLsCapture EamDecodeCapture(EamLsRuntime runtime, int capture) {
    if (runtime == EamLsRuntime::Unknown || (capture != 0 && capture != 1)) return EamLsCapture::Other;
    const int wgc = runtime == EamLsRuntime::V330 ? 0 : 1;
    return capture == wgc ? EamLsCapture::Wgc : EamLsCapture::Dxgi;
}

inline constexpr EamLsFg EamDecodeFg(EamLsRuntime runtime, int fg) {
    if (runtime == EamLsRuntime::Unknown) return EamLsFg::Other;
    if (fg == 0) return EamLsFg::Off;
    if (runtime == EamLsRuntime::V330 && fg == 1) return EamLsFg::Lsfg4;
    if (fg == (runtime == EamLsRuntime::V330 ? 2 : 1)) return EamLsFg::Lsfg3;
    return EamLsFg::Other;
}

inline EamFrameSupport EamProfileSupport(EamLsRuntime runtime, bool configured, int fg, int capture, int scaler) {
    if (runtime == EamLsRuntime::Unknown) return EamFrameSupport::UnsupportedRuntime;
    if (!configured) return EamFrameSupport::SettingsChanging;
    if (EamDecodeCapture(runtime, capture) != EamLsCapture::Wgc) return EamFrameSupport::UnsupportedCapture;
    const auto mode = EamDecodeFg(runtime, fg);
    if (mode == EamLsFg::Other) return EamFrameSupport::UnsupportedFrameGeneration;
    if (mode == EamLsFg::Off && scaler != 0 && scaler != 3) return EamFrameSupport::UnsupportedScaler;
    return EamFrameSupport::Ready;
}

inline const char* EamSupportText(EamFrameSupport support) {
    switch (support) {
    case EamFrameSupport::Ready: return nullptr;
    case EamFrameSupport::Waiting: return "Waiting for a real capture; start scaling a game";
    case EamFrameSupport::UnsupportedCapture:
        return "Scaling blocked. In the active Lossless Scaling profile, select WGC under Capture API and start scaling again.";
    case EamFrameSupport::UnsupportedWindows:
        return "Scaling blocked. WGC requires Windows 11 24H2 (build 26100) or newer. Update Windows or turn off compatibility mode for Lossless Scaling.";
    case EamFrameSupport::UnsupportedFrameGeneration:
        return "Capture paused: unsupported frame generation. Disable NR, select LSFG 4 (LS 3.3), LSFG 3 or FG Off, then restart scaling";
    case EamFrameSupport::UnsupportedScaler:
        return "Capture paused: this scaler is unsupported with FG Off. Disable NR, select Scaling Off or NIS, then restart scaling";
    case EamFrameSupport::UnrecognizedShader:
        return "Capture paused: LS compute shader could not be identified. Disable NR, restart LS; check the manager log";
    case EamFrameSupport::UnsupportedTexture:
        return "Capture paused: unsupported capture texture or allocation failed. Disable NR; use SDR or scRGB and check capture size/VRAM";
    case EamFrameSupport::SettingsChanging:
        return "Waiting for Lossless Scaling to finish applying settings; if stuck, disable NR and restart scaling";
    case EamFrameSupport::UnsupportedRuntime:
        return "Scaling blocked. Cannot verify WGC with this Lossless Scaling DLL. Use version 3.3.0.0 or 3.2.2.0 and repair the manager installation.";
    case EamFrameSupport::HookUnavailable:
        return "Capture hook unavailable. Restart Lossless Scaling; repair the manager installation and check the log";
    case EamFrameSupport::CallbackFailed:
        return "Capture paused: the NR callback failed. Disable NR and restart Lossless Scaling; check the log";
    }
    return "Capture state unavailable; restart Lossless Scaling and check the log";
}
