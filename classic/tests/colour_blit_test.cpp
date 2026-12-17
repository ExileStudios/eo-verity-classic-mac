#include <verity/gfx/Blit.h>
#include <verity/gfx/Convert.h>

#include <cassert>
#include <cstring>

using namespace verity::gfx;

int main()
{
    PixelBuffer dib(1, 1, {32, 0xFF0000U, 0x00FF00U, 0x0000FFU});
    const std::uint8_t bgrx[] = {0x56, 0x34, 0x12, 0};
    std::memcpy(dib.Row(0), bgrx, sizeof bgrx);
    PixelBuffer display(3, 1, kFormatXrgb32);
    display.Set(1, 0, dib.Get(0, 0));
    display.Set(2, 0, 0xFFFFFF);
    int pitch = 0;
    auto* locked = display.LockRaw(1, 0, 3, 1, pitch);
    std::uint32_t pixels[2];
    std::memcpy(pixels, locked, sizeof pixels);
    assert(pixels[0] == 0x123456);
    assert(pixels[1] == 0xFFFFFF);
    pixels[1] &= 0xFEFEFE;
    std::memcpy(locked, pixels, sizeof pixels);
    display.UnlockRaw();
    assert(display.Get(2, 0) == 0xFEFEFE);

    for (const auto format : {kFormatRgb565, kFormatXrgb32}) {
        PixelBuffer image(13, 7, format);
        PixelBuffer screen(16, 12, format);
        image.Fill(1, 1, 12, 6, 0x1234);
        image.Set(5, 3, 0);
        screen.Fill(0, 0, 16, 12, 0x4567);
        StretchOptions options;
        options.key = ColorKey{0, 0};
        Stretch(screen, {2, 4, 13, 9}, image, {1, 1, 12, 6}, options, {4, 5, 9, 8});
        for (int y = 0; y < screen.height(); ++y)
            for (int x = 0; x < screen.width(); ++x) {
                const bool copied = x >= 4 && x < 9 && y >= 5 && y < 8 && !(x == 6 && y == 6);
                assert(screen.Get(x, y) == (copied ? 0x1234 : 0x4567));
            }
        Stretch(screen, {0, 2, 13, 9}, image, Bounds(image), {}, Bounds(screen));
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                assert(screen.Get(x, y + 2) == image.Get(x, y));
    }
}
