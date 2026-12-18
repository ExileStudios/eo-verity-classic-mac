// Text on a 1-bit surface (the small-memory build, through the Graphics.cpp patch). The game draws much of its text in
// light colours over the colour build's mid-tone wood and fields. At 1 bit those backgrounds are white or black, and
// light text over white (or dark text over black) is not there at all. So a line of text whose ink falls on the same
// side as most of what lies under it is drawn in the other colour: pure black over white, pure white over black.
// Text that already stands out is drawn as the game asks. classic/docs/DEVIATIONS.md, "Surfaces".
#pragma once

#include <verity/gfx/PixelBuffer.h>
#include <verity/text/FontLibrary.h>

#include <algorithm>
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
        const auto* opaque = buffer.OpaqueRow(row);
        const auto* bits = buffer.InkRow(row);
        for (int column = x; column < x + w; column += 4) {
            if (column < 0 || column >= buffer.width())
                continue;
            const unsigned bit = 0x80U >> (column & 7);
            if (opaque[column >> 3] & bit) {
                if (bits[column >> 3] & bit)
                    ++black;
                else
                    ++white;
            }
        }
    }
    if (light_ink && white > 2 * black)
        return 0x000000U;
    if (!light_ink && black > 2 * white)
        return 0xFFFFFFU;
    return ink;
}

struct MonoTextInk {
    explicit MonoTextInk(std::uint32_t raw);

    std::uint8_t pattern[4];
    bool keyed;
};

// Full coverage uses the same dither as Set, once per string. Leave antialiased pixels to the original blender.
template <class Partial>
void DrawGlyph(verity::gfx::PixelBuffer& buffer, int x, int y, const verity::text::Glyph& glyph, const MonoTextInk& ink,
               Partial partial)
{
    const int left = std::max(x, 0);
    const int right = std::min(x + glyph.width, buffer.width());
    if (left >= right)
        return;
    const bool clear = ink.keyed && !buffer.opaque_only();
    for (int row = std::max(y, 0); row < std::min(y + glyph.height, buffer.height()); ++row) {
        auto* bits = buffer.InkRow(row);
        auto* opaque = buffer.opaque_only() ? nullptr : buffer.OpaqueRow(row);
        const auto* coverage = glyph.coverage.data() + (row - y) * glyph.width + (left - x);
        const unsigned pattern = ink.pattern[row & 3];
        for (int col = left; col < right; ++col, ++coverage) {
            if (!*coverage)
                continue;
            if (*coverage != UINT8_MAX) {
                partial(col, row, *coverage);
                continue;
            }
            const unsigned mask = 0x80U >> (col & 7);
            const int byte = col >> 3;
            if (clear) {
                bits[byte] &= ~mask;
                opaque[byte] &= ~mask;
            } else {
                bits[byte] = static_cast<std::uint8_t>((bits[byte] & ~mask) | (pattern & mask));
                if (opaque)
                    opaque[byte] |= mask;
            }
        }
    }
}

// [code] Gfx_edits.cpp, DrawEditBoxes uses the 4 x 4 corner whose only inset is one pixel on the end rows.
inline void DrawEditFrame(verity::gfx::PixelBuffer& buffer, int x, int y, int right, int bottom, bool fill,
                          std::uint32_t brush, bool outline, std::uint32_t pen)
{
    if (fill)
        buffer.Fill(x + outline, y + 1, right - outline, bottom - 1, brush);
    if (outline) {
        buffer.Fill(x, y + 1, x + 1, bottom - 1, pen);
        buffer.Fill(right - 1, y + 1, right, bottom - 1, pen);
    }
    if (fill || outline) {
        buffer.Fill(x + 1, y, right - 1, y + 1, outline ? pen : brush);
        buffer.Fill(x + 1, bottom - 1, right - 1, bottom, outline ? pen : brush);
    }
}

} // namespace classic
