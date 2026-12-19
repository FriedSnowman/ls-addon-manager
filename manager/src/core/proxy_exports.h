// Lossless.dll's exports. The linker forwards each one to Lossless_original.dll, so Lossless Scaling calls the real function with no code of ours
// in between. main.cpp handles the scaling lifecycle (Init, ApplySettings, Activate, UnInit).
// Included by main.cpp only.
#pragma once

#define EAM_FORWARD(name) __pragma(comment(linker, "/export:" #name "=Lossless_original." #name))
EAM_FORWARD(GetAdapterNames)
EAM_FORWARD(GetDisplayNames)
EAM_FORWARD(GetDwmRefreshRate)
EAM_FORWARD(GetForegroundWindowEx)
EAM_FORWARD(IsWindowsBuildAtLeast)
EAM_FORWARD(SetDriverSettings)
EAM_FORWARD(SetWindowsSettings)
#undef EAM_FORWARD
