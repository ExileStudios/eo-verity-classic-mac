// Text on a 1-bit surface (the small-memory build, through the Graphics.cpp patch). The game draws much of its text in
// light colours over the colour build's mid-tone wood and fields. At 1 bit those backgrounds are white or black, and
// light text over white (or dark text over black) is not there at all. So a line of text whose ink falls on the same
// side as most of what lies under it is drawn in the other colour: pure black over white, pure white over black.
// Text that already stands out is drawn as the game asks. classic/docs/DEVIATIONS.md, "Surfaces".
#pragma once

#include <verity/gfx/PixelBuffer.h>

#include <cstdint>

namespace classic {

// The ink (a GDI COLORREF, 0x00BBGGRR) to draw a w x h line of text at (x, y) with, on `buffer`.
inline std::uint32_t ContrastInk(const verity::gfx::PixelBuffer& buffer, int x, int y, int w, int h, std::uint32_t ink)
{
    if (!buffer.mono() || w <= 0 || h <= 0)
        return ink;
    const unsigned red = ink & 0xFFU;
    const unsigned green = (ink >> 8) & 0xFFU;
    const unsigned blue = (ink >> 16) & 0xFFU;
    const bool light_ink = (red * 77U + green * 150U + blue * 29U) >> 8 >= 128;
    // Every second row and fourth column under the line, inside the surface.
    int white = 0;
    int black = 0;
    for (int row = y; row < y + h; row += 2) {
        if (row < 0 || row >= buffer.height())
            continue;
        for (int column = x; column < x + w; column += 4) {
            if (column < 0 || column >= buffer.width())
                continue;
            const std::uint32_t under = buffer.Get(column, row);
            if (under == 0xFFFFU)
                ++white;
            else if (under != 0)
                ++black;
        }
    }
    if (light_ink && white > 2 * black)
        return 0x000000U;
    if (!light_ink && black > 2 * white)
        return 0xFFFFFFU;
    return ink;
}

} // namespace classic
