#include "host_impl.h"
#include "metrics.h"
#include "../config/config_manager.h"
#include "../core/d3d11_hook.h"
#include "../core/real_frame_hook.h"
#include "../gui/icon_loader.h"
#include "../event/event_system.h"
#include "../log/logger.h"
#include "../../sdk/include/eam/version.h"
#include <algorithm>
#include <intrin.h>
#include <windows.h>

namespace eam {

namespace {

// Addons may pass null for any text; the registries want real strings.
const char* Text(const char* s) { return s ? s : ""; }

// The module (addon DLL) that code at `address` belongs to.
void* ModuleAt(void* address) {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(address), &module);
    return module;
}

// Sets, replaces or removes the hook of one owner: the calling module and its userData. Two addons that both pass no userData keep a callback
// each; one addon passing different userData values keeps one per value.
template <class Hook, class Callback>
void SetHook(std::vector<Hook>& hooks, Callback callback, void* owner, void* module) {
    const auto mine = std::find_if(hooks.begin(), hooks.end(), [&](const Hook& h) { return h.owner == owner && h.module == module; });
    if (!callback) {
        if (mine != hooks.end()) hooks.erase(mine);
    } else if (mine != hooks.end()) {
        mine->callback = callback;
    } else {
        hooks.push_back({ callback, owner, module });
    }
}

// Dispatch callbacks run on Lossless Scaling's render thread, where a fault would end the process. Kept apart from anything that owns
// C++ objects: a function with a __try block cannot also have destructors to run.
bool CallPre(EamPreDispatchCallback cb, uint32_t x, uint32_t y, uint32_t z, void* owner, bool* skip) {
    __try { *skip = cb(x, y, z, owner); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool CallPost(EamPostDispatchCallback cb, uint32_t x, uint32_t y, uint32_t z, void* owner) {
    __try { cb(x, y, z, owner); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

bool CallReal(EamRealFrameCallback cb, EamRealFrameWriter writer, const EamRealFrame& frame,
              EamFrameWrite& write, void* owner, bool* applied) {
    __try { *applied = writer ? writer(frame, write, owner) : cb(frame, owner); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Removes the callbacks that faulted (marked with a null callback) and says so once for each.
template <class Hook>
void DropFaulted(std::vector<Hook>& hooks, const char* kind) {
    for (const Hook& h : hooks)
        if (!h.callback) LOG_ERROR("Host", "An addon's %s-dispatch callback faulted and was removed (owner %p); the addon may need restarting", kind, h.owner);
    hooks.erase(std::remove_if(hooks.begin(), hooks.end(), [](const Hook& h) { return !h.callback; }), hooks.end());
}

} // namespace

void HostImpl::Log(EamLogLevel level, const char* message) {
    Logger::Instance().Log(static_cast<LogLevel>(level), "Addon", "%s", Text(message));
}

// ---- settings

const char* HostImpl::GetConfig(const char* addonId, const char* key, const char* defaultVal) {
    std::string value = ConfigManager::Instance().Get(Text(addonId), Text(key), Text(defaultVal));
    std::lock_guard<std::mutex> lock(m_bufferMutex);
    m_returnBuffers.push_back(std::move(value));
    if (m_returnBuffers.size() > kReturnBufferCount) m_returnBuffers.pop_front();
    return m_returnBuffers.back().c_str();
}

void HostImpl::SetConfig(const char* addonId, const char* key, const char* value) {
    ConfigManager::Instance().Set(Text(addonId), Text(key), Text(value));
}

void HostImpl::SaveConfig() { ConfigManager::Instance().Save(); }

uint32_t HostImpl::GetHostVersion() { return EAM_API_VERSION_INT; }

// ---- events

void HostImpl::SubscribeEvent(uint32_t eventId, EamEventCallback callback, void* userData) {
    EventBus::Instance().Subscribe(eventId, callback, userData);
}

void HostImpl::UnsubscribeEvent(uint32_t eventId, EamEventCallback callback) {
    EventBus::Instance().Unsubscribe(eventId, callback);
}

void HostImpl::PublishEvent(uint32_t eventId, const void* data, uint32_t dataSize) {
    EventBus::Instance().Publish(eventId, data, dataSize);
}

// ---- Direct3D 11

void* HostImpl::GetD3D11Device() { return m_d3d11Device; }
void* HostImpl::GetD3D11DeviceContext() { return m_d3d11Context; }

void HostImpl::SetD3D11Device(void* device, void* context) {
    m_d3d11Device = device;
    m_d3d11Context = context;
}

void* HostImpl::GetCurrentComputeShader() { return D3D11Hook::GetCurrentComputeShader(); }
uint32_t HostImpl::GetDispatchCount() { return D3D11Hook::GetDispatchCount(); }
void* HostImpl::GetDispatchingContext() { return D3D11Hook::DispatchingContext(); }
void* HostImpl::CreateImage(const void* rgba, uint32_t width, uint32_t height, uint32_t pitch) { return MakeImageTexture(rgba, width, height, pitch); }
void HostImpl::ReleaseImage(void* image) { if (image) static_cast<IUnknown*>(image)->Release(); }

// ---- dispatch callbacks

void HostImpl::SetPreDispatchCallback(EamPreDispatchCallback callback, void* userData) {
    std::lock_guard<std::mutex> lock(m_dispatchMutex);
    SetHook(m_preHooks, callback, userData, ModuleAt(_ReturnAddress()));
    Recount();
}

void HostImpl::SetPostDispatchCallback(EamPostDispatchCallback callback, void* userData) {
    std::lock_guard<std::mutex> lock(m_dispatchMutex);
    SetHook(m_postHooks, callback, userData, ModuleAt(_ReturnAddress()));
    Recount();
}

bool HostImpl::InvokePreDispatch(uint32_t x, uint32_t y, uint32_t z) {
    if (!m_preCount.load(std::memory_order_relaxed)) return false;
    std::lock_guard<std::mutex> lock(m_dispatchMutex);
    bool skip = false, faulted = false;
    for (auto& hook : m_preHooks) {
        bool wantsSkip = false;
        if (!CallPre(hook.callback, x, y, z, hook.owner, &wantsSkip)) { hook.callback = nullptr; faulted = true; continue; }
        if (wantsSkip) skip = true;   // all of them run, even after one asks to skip
    }
    if (faulted) { DropFaulted(m_preHooks, "pre"); Recount(); }
    return skip;
}

void HostImpl::InvokePostDispatch(uint32_t x, uint32_t y, uint32_t z) {
    if (!m_postCount.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(m_dispatchMutex);
    bool faulted = false;
    for (auto& hook : m_postHooks)
        if (!CallPost(hook.callback, x, y, z, hook.owner)) { hook.callback = nullptr; faulted = true; }
    if (faulted) { DropFaulted(m_postHooks, "post"); Recount(); }
}

bool HostImpl::SetRealFrameCallback(EamRealFrameCallback cb, void* user) {
    return SetRealHook(cb, nullptr, user, ModuleAt(_ReturnAddress()));
}
bool HostImpl::SetRealFrameWriter(EamRealFrameWriter writer, void* user) {
    return SetRealHook(nullptr, writer, user, ModuleAt(_ReturnAddress()));
}
void HostImpl::ClearRealHook() {
    m_realHook = {};
    m_writer = nullptr;
    m_realRequired.store(false, std::memory_order_release);
    m_realKind.store(RealKind::None, std::memory_order_release);
    m_realModule.store(nullptr, std::memory_order_release);
}
bool HostImpl::SetRealHook(EamRealFrameCallback cb, EamRealFrameWriter writer, void* user, void* module) {
    const auto owner = m_realModule.load(std::memory_order_acquire);
    if (owner && owner != module) return false;
    std::lock_guard<std::mutex> lock(m_realMutex);
    if (HasRealFrameCallback() && m_realHook.module != module) return false;
    if (!cb && !writer) { ClearRealHook(); return true; }
    m_realHook = {cb, user, module};
    m_writer = writer;
    m_realModule.store(module, std::memory_order_release);
    m_realKind.store(writer ? RealKind::Writer : RealKind::Legacy, std::memory_order_release);
    return true;
}
EamFrameSupport HostImpl::GetRealFrameSupport() { return RealFrameHook::Support(); }
void HostImpl::RequireRealFrameProcessing(bool required) {
    // A paused callback holds m_realMutex. Its owner must be able to release the
    // requirement from the UI/shutdown thread without waiting for that callback.
    if (m_realModule.load(std::memory_order_acquire) == ModuleAt(_ReturnAddress()))
        m_realRequired.store(required, std::memory_order_release);
}
bool HostImpl::InvokeRealFrame(const EamRealFrame& frame, void* historyUav) {
    std::lock_guard<std::mutex> lock(m_realMutex);
    if (!RealFrameActive()) return false;
    // Select the contract under the registration lock. An addon may have been
    // replaced since the dispatch hook first checked for an active transform.
    if (!m_writer && frame.context) {
        auto* ctx = static_cast<ID3D11DeviceContext*>(frame.context);
        ctx->CopySubresourceRegion(static_cast<ID3D11Texture2D*>(frame.output), 0, 0, 0, 0,
                                   static_cast<ID3D11Texture2D*>(frame.original), 0, nullptr);
    }
    EamFrameWrite write{historyUav};
    bool applied = false;
    if (!CallReal(m_realHook.callback, m_writer, frame, write, m_realHook.owner, &applied)) {
        RealFrameHook::CallbackFailed();
        LOG_ERROR("Host", "Real-frame transform faulted; required processing is paused until disabled");
        while (RealFrameRequired()) Sleep(25);
        ClearRealHook();
        return false;
    }
    if (write.destination != EamFrameDestination::Output && write.destination != EamFrameDestination::Original &&
        !(historyUav && write.destination == EamFrameDestination::History)) applied = false;
    if (!applied && RealFrameRequired()) RealFrameHook::CallbackFailed();
    while (!applied && RealFrameRequired()) Sleep(25);
    return applied && write.destination == EamFrameDestination::Output;
}

// ---- live status and metrics

void HostImpl::SetStatus(const char* addonId, const char* text, int level) {
    Metrics::Instance().SetStatus(Text(addonId), Text(text), level);
}

void HostImpl::PublishMetric(const char* addonId, const char* key, double value, const char* unit) {
    Metrics::Instance().Publish(Text(addonId), Text(key), value, Text(unit));
}

size_t HostImpl::ForgetCode(uintptr_t begin, uintptr_t end) {
    const auto inside = [&](auto& hook) { const uintptr_t at = reinterpret_cast<uintptr_t>(hook.callback); return at >= begin && at < end; };
    size_t removed = 0;
    {
        std::lock_guard<std::mutex> lock(m_dispatchMutex);
        const size_t before = m_preHooks.size() + m_postHooks.size();
        m_preHooks.erase(std::remove_if(m_preHooks.begin(), m_preHooks.end(), inside), m_preHooks.end());
        m_postHooks.erase(std::remove_if(m_postHooks.begin(), m_postHooks.end(), inside), m_postHooks.end());
        Recount();
        removed = before - (m_preHooks.size() + m_postHooks.size());
    }
    const auto module = reinterpret_cast<uintptr_t>(m_realModule.load(std::memory_order_acquire));
    if (module >= begin && module < end) {
        std::lock_guard<std::mutex> lock(m_realMutex);
        const auto writer = reinterpret_cast<uintptr_t>(m_writer);
        if (inside(m_realHook) || (writer >= begin && writer < end)) {
            ClearRealHook();
            ++removed;
        }
    }
    return removed;
}

size_t HostImpl::DispatchHookCount() {
    std::lock_guard<std::mutex> lock(m_dispatchMutex);
    return m_preHooks.size() + m_postHooks.size() + HasRealFrameCallback();
}

} // namespace eam
