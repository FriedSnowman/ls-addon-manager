#pragma once
#include "eam/real_frame_status.h"
#include <atomic>

namespace eam {

// LS silently substitutes DXGI below this build, even when ApplySettings says WGC.
inline constexpr unsigned kMinimumWgcBuild = 26100;

// The proxy gates scaling independently of NR, addon loading and D3D hooks.
// Only a completed, verified WGC ApplySettings arms the next start.
class ScalingGate {
public:
    void Initialize(EamLsRuntime runtime, unsigned build, bool lsAcceptsBuild) {
        runtime_ = runtime;
        platform_ = build < kMinimumWgcBuild ? EamFrameSupport::UnsupportedWindows
                  : runtime == EamLsRuntime::Unknown ? EamFrameSupport::UnsupportedRuntime
                  : !lsAcceptsBuild ? EamFrameSupport::UnsupportedWindows
                  : EamFrameSupport::Waiting;
        Reset();
    }

    void Reset() {
        active_ = false;
        state_ = platform_;
    }

    EamFrameSupport State() const { return state_.load(); }

    template <class Forward>
    bool Apply(int capture, Forward forward) {
        if (platform_ != EamFrameSupport::Waiting) return false;
        // Check the complete int before the render hook packs settings into bytes.
        if (EamDecodeCapture(runtime_, capture) != EamLsCapture::Wgc) {
            state_ = EamFrameSupport::UnsupportedCapture;
            return false;
        }
        state_ = EamFrameSupport::SettingsChanging;
        forward();
        state_ = EamFrameSupport::Ready;
        return true;
    }

    // Activate is a toggle. A stop must remain possible after a profile change.
    // LS also stops by itself when a target closes, so track its status callback.
    void ObserveStatus(int status) {
        if (status == 0) active_ = false;
        if (status == 2 && State() == EamFrameSupport::Ready) active_ = true;
    }

    const char* StartError() const {
        if (active_) return nullptr;
        const auto state = State();
        if (state == EamFrameSupport::Waiting || state == EamFrameSupport::SettingsChanging)
            return "Scaling blocked. Apply a Lossless Scaling profile with Capture API set to WGC and try again.";
        return EamSupportText(state);
    }

private:
    EamLsRuntime runtime_ = EamLsRuntime::Unknown;
    EamFrameSupport platform_ = EamFrameSupport::UnsupportedRuntime;
    std::atomic<EamFrameSupport> state_{EamFrameSupport::Waiting};
    std::atomic<bool> active_{false};
};

} // namespace eam
