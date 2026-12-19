#pragma once
#include <cstdint>

namespace nr {
// Numeric values are shared with the conversion and motion shaders in hdr_hlsl.h.
enum class FrameEncoding : uint32_t { Sdr = 0, ScRgb = 1, Hdr10 = 2 };
} // namespace nr
