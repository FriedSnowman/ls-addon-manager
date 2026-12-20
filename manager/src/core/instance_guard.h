#pragma once
// One manager per Lossless Scaling folder. Lossless Scaling allows one copy of itself: a second start loads Lossless.dll (so this manager),
// hands over to the copy that is already running and exits a moment later. That second copy must not start a second window, tray icon,
// hotkey, set of addons or settings file writer while it lives. The first manager to start in a folder holds a named mutex for it; any later
// one sees it taken and only forwards to Lossless_original.dll.
#include <memory>
#include <string>

namespace eam {
namespace instance {

// True when this process now owns the folder (it is the first). The same folder written another way (case, a trailing separator) is the same folder.
bool Claim(const std::wstring& folder);
// Lets go of the folder (at shutdown, and in tests).
void Release();
// The name of the mutex for a folder (for tests and the log).
std::wstring MutexName(const std::wstring& folder);

// DLL_PROCESS_DETACH supplies a non-null reserved pointer when the process is exiting.
// Addon DLLs may already have destroyed their globals. Stop and the manager destructor
// can both call into those DLLs. Let Windows reclaim the manager on exit and release
// the folder mutex promptly for a relaunch.
template<class Manager>
void Detach(std::unique_ptr<Manager>& manager, const void* reserved) {
    if (reserved) {
        manager.release();
    } else if (manager) {
        manager->Stop();
        manager.reset();
    }
    Release();
}

} // namespace instance
} // namespace eam
