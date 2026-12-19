#pragma once
#include <windows.h>

namespace eam {
// Get the actual build independently of the application manifest. Zero means unknown.
inline OSVERSIONINFOW WindowsVersionInfo() {
    using Query = LONG (WINAPI*)(OSVERSIONINFOW*);
    OSVERSIONINFOW version{sizeof version};
    const HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    const auto query = nt ? reinterpret_cast<Query>(GetProcAddress(nt, "RtlGetVersion")) : nullptr;
    if (!query || query(&version) != 0) return {};
    return version;
}
}
