// How a 16-bit 565 colour becomes a 1-bit pixel in the mono surfaces (shim/verity/gfx/PixelBuffer.h): its luminance
// against a 4 x 4 ordered-dither threshold at the pixel's place. Black ink is QuickDraw's 1.
#pragma once

#include <cstdint>

namespace classic {

// What a mono pixel reads back as (PixelBuffer::Get): never 0, which is the colour key.
inline constexpr std::uint32_t kMonoBlack = 0x0001U;
inline constexpr std::uint32_t kMonoWhite = 0xFFFFU;

// The thresholds (0..255) of a 4 x 4 Bayer matrix.
inline constexpr std::uint8_t kBayer[4][4] = {
    {8, 136, 40, 168},
    {200, 72, 232, 104},
    {56, 184, 24, 152},
    {248, 120, 216, 88},
};

// Luminance 0..255 of a 565 value (ITU-R 601 weights). Every product and their sum fit 16 bits (at most 65,242), so
// the 68000 multiplies with MULU.W instead of calling the library's 32-bit multiply: this runs for every pixel the
// game's alpha blends write back (the profile's __mulsi3).
inline unsigned MonoLuminance(std::uint32_t value)
{
    const auto red = static_cast<std::uint16_t>((value >> 11) & 0x1FU);
    const auto green = static_cast<std::uint16_t>((value >> 5) & 0x3FU);
    const auto blue = static_cast<std::uint16_t>(value & 0x1FU);
    const auto sum = static_cast<std::uint16_t>(red * std::uint16_t{633} + green * std::uint16_t{607} +
                                                blue * std::uint16_t{238});
    return sum >> 8;
}

struct MonoStretch {
    std::uint8_t level[256];
};

// MonoLevel's stretch of each luminance, worked out at compile time (no divide per pixel).
constexpr MonoStretch MakeMonoStretch()
{
    constexpr unsigned kDark = 48;
    constexpr unsigned kLight = 160;
    MonoStretch table{};
    for (unsigned luminance = 0; luminance < 256; ++luminance)
        table.level[luminance] = static_cast<std::uint8_t>(
            luminance < kDark ? 0 : luminance >= kLight ? 255 : (luminance - kDark) * 255U / (kLight - kDark));
    return table;
}

inline constexpr MonoStretch kMonoStretch = MakeMonoStretch();

// The luminance the dither compares, stretched: what the game draws at run time (text fields, bars, text, its
// rectangles) comes out solid where it is light (from 160: the input fields, the panels' light fills) or dark (under
// 48: outlines, text), and only the true mid-tones between are dithered. A field dithered at its own luminance read as
// a grey screen the typed text was lost in. The graphics libraries come already converted (classic/tools/egf1bit.py).
inline unsigned MonoLevel(std::uint32_t value)
{
    return kMonoStretch.level[MonoLuminance(value)];
}

inline bool MonoInk(std::uint32_t value, int x, int y)
{
    return MonoLevel(value) < kBayer[y & 3][x & 3];
}

// The ink bits of 8 pixels of one colour starting at a column that is a multiple of 8 (the pattern repeats every 4).
inline std::uint8_t MonoInkByte(std::uint32_t value, int y)
{
    const unsigned luminance = MonoLevel(value);
    std::uint8_t bits = 0;
    for (int i = 0; i < 8; ++i)
        if (luminance < kBayer[y & 3][i & 3])
            bits = static_cast<std::uint8_t>(bits | (0x80U >> i));
    return bits;
}

} // namespace classic
