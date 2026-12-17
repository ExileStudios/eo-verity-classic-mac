// Link with mac/src/gfx/{Blit,PixelBuffer,RelocatableBytes}.cpp and platform/src/gfx/Shapes.cpp on Retro68.
#include <classic/MonoText.h>
#include <classic/SurfaceBlend.h>
#include <verity/gfx/Blit.h>
#include <verity/gfx/Shapes.h>

#include <cassert>

using namespace verity::gfx;

void CheckText(PixelBuffer& actual, PixelBuffer& expected)
{
    const verity::text::Glyph glyph{5, -1, 5, 2, {0, 255, 255, 127, 255, 255, 0, 255, 0, 255}};
    for (unsigned ink : {0U, 1U, 0x6B4DU, 0xFFFFU}) {
        for (int x : {-2, 6, 15}) {
            const int y = x < 0 ? -1 : 2;
            classic::DrawGlyph(actual, x, y, glyph, classic::MonoTextInk(ink), [&](int col, int row, unsigned alpha) {
                assert(alpha == 127);
                actual.Set(col, row, 0x1234);
            });
            for (int row = 0; row < glyph.height; ++row)
                for (int col = 0; col < glyph.width; ++col) {
                    const auto alpha = glyph.coverage[row * glyph.width + col];
                    if (alpha && x + col >= 0 && x + col < expected.width() && y + row >= 0)
                        expected.Set(x + col, y + row, alpha == 255 ? ink : 0x1234);
                }
            for (int row = 0; row < expected.height(); ++row)
                for (int col = 0; col < expected.width(); ++col)
                    assert(actual.Get(col, row) == expected.Get(col, row));
        }
    }
}

int main()
{
    PixelBuffer text(17, 4, kFormatRgb565), reference(17, 4, kFormatRgb565);
    CheckText(text, reference);
    PixelBuffer plain(17, 4, kFormatRgb565, PixelBuffer::OpaqueOnly{});
    PixelBuffer expected(17, 4, kFormatRgb565, PixelBuffer::OpaqueOnly{});
    CheckText(plain, expected);
    const auto shape = RoundRectShape(13, 4, 4, 4);
    for (bool fill : {false, true})
        for (bool outline : {false, true}) {
            text.Fill(0, 0, 17, 4, 0);
            classic::DrawEditFrame(text, 1, 0, 14, 4, fill, 0xFFFF, outline, 1);
            for (int i = 0; i < 52; ++i) {
                const unsigned raw = outline && shape[i] == kShapePen ? 1 : fill && shape[i] ? 0xFFFF : 0;
                assert(text.Get(1 + i % 13, i / 13) == raw);
            }
        }

    PixelBuffer source(32, 4, kFormatRgb565, PixelBuffer::OpaqueOnly{});
    PixelBuffer dest(40, 5, kFormatRgb565);
    for (int y = 0; y < source.height(); ++y)
        for (int x = 0; x < source.width(); ++x)
            source.Set(x, y, (x + y) % 3 == 0 ? 0 : 0xFFFF);

    // Unscaled windowed blits are often clipped to the window's client area.
    Stretch(dest, {0, 1, 32, 5}, source, {0, 0, 32, 4}, {}, {8, 2, 24, 4});
    for (int y = 0; y < dest.height(); ++y)
        for (int x = 0; x < dest.width(); ++x)
            assert(dest.Get(x, y) == (x >= 8 && x < 24 && y >= 2 && y < 4 ? source.Get(x, y - 1) : 0));

    // A keyed, unaligned copy leaves transparent pixels and its clipped edges untouched.
    PixelBuffer sprite(16, 1, kFormatRgb565);
    PixelBuffer frame(32, 1, kFormatRgb565, PixelBuffer::OpaqueOnly{});
    frame.Fill(0, 0, 32, 1, 0xFFFF);
    sprite.Set(1, 0, 0x0001);
    sprite.Set(5, 0, 0x0001);
    StretchOptions options;
    options.key = ColorKey{0, 0};
    Stretch(frame, {3, 0, 19, 1}, sprite, {0, 0, 16, 1}, options, {5, 0, 19, 1});
    for (int x = 0; x < frame.width(); ++x)
        assert(frame.Get(x, 0) == (x == 8 ? 0x0001 : 0xFFFF));

    PixelBuffer overlay(32, 4, kFormatRgb565);
    PixelBuffer background(48, 4, kFormatRgb565, PixelBuffer::OpaqueOnly{});
    overlay.Fill(0, 0, 32, 4, 0x0001);
    overlay.Set(4, 0, 0);
    for (const int offset : {0, 3, 16}) {
        background.Fill(0, 0, 48, 4, 0xFFFF);
        Blend565(background, offset, 0, overlay, Bounds(overlay));
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 48; ++x) {
                const bool inside = x >= offset && x < offset + 32 && (x != offset + 4 || y != 0);
                assert(background.Get(x, y) == (inside && !((x + y) & 1) ? 0x0001 : 0xFFFF));
            }
    }
    Blend565(background, -1, 0, overlay, Bounds(overlay), 256);
    assert(background.Get(0, 0) == 0x0001);
    assert(background.Get(3, 0) == 0xFFFF);
}
