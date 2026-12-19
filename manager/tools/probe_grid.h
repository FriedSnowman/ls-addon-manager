#pragma once
#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

// Two inputs for the same horizontal pan. Only the tile origins differ.
namespace probe_grid {
enum class Pattern { Regular, Offset };
constexpr int Pitch = 40, Side = 20, MaxOffset = 9;
constexpr unsigned Period = 2040; // 51 columns, where the red channel also repeats
constexpr unsigned Step = 2;
constexpr uint32_t Background = 0xff050505;

// One horizontal period, stored as R8G8B8A8. Generate the layout once so a
// tile keeps its colour and offset as it moves into and out of the frame.
inline std::vector<uint32_t> MakeStrip(Pattern pattern, int height) {
    std::vector<uint32_t> pixels(Period * height, Background);
    std::mt19937 rng(13);
    auto offset = [&]() {
        return pattern == Pattern::Offset ? int(rng() % (2 * MaxOffset + 1)) - MaxOffset : 0;
    };
    for (int y = 0; y < height + MaxOffset; y += Pitch) {
        for (int x = 0; x < int(Period); x += Pitch) {
            const int left = x + offset();
            const int top = y + offset();
            const uint32_t colour = 0xffb30000u | ((y % 255) << 8) | (x % 255);
            for (int row = (std::max)(top, 0); row < (std::min)(top + Side, height); ++row)
                for (int col = left; col < left + Side; ++col)
                    pixels[row * Period + (col < 0 ? col + int(Period) : col)] = colour;
        }
    }
    return pixels;
}

// Copy from the right edge of the strip first, then wrap to the left.
// This also covers windows wider than one period without a motion reset.
template<class Copy>
void ForEachSpan(unsigned frame, unsigned width, Copy copy) {
    unsigned src = (Period - (frame * Step) % Period) % Period;
    unsigned dst = 0;
    while (dst < width) {
        const unsigned count = (std::min)(Period - src, width - dst);
        copy(src, dst, count);
        dst += count;
        src = 0;
    }
}
} // namespace probe_grid
