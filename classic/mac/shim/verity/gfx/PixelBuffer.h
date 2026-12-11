// verity/gfx/PixelBuffer.h for the classic Mac, in place of platform/include/verity/gfx/PixelBuffer.h (this folder
// comes first on the include path). The same class and the same formats, with one addition: how a format's pixels are
// stored (PixelFormat::storage), so the display's surfaces can be kept in the Mac's own way:
//
// - kLittleEndian: as Verity stores every format (the DIB's byte order). Bitmaps loaded from the game's files keep it.
// - kNative16: 16-bit pixels in the processor's byte order. The faithful build's display format. Verity's game code
//   reads and writes locked surfaces as 16-bit words (client/game/Gfx_alpha.cpp, two pixels at a time as an int);
//   on a big-endian Mac that is only right when the words are stored big-endian (classic/docs/UPSTREAM.md).
// - kMono: two bits a pixel, an ink plane (1 = black, as QuickDraw draws) and an opaque plane (the pixel is not the
//   colour key, black 0x0000, which is every key the game sets). The small-memory build's display format: its
//   surfaces take an eighth of the memory, and the screen is a copy of the ink plane. Get and Set still speak 16-bit
//   565 values: Set dithers, Get gives back white (0xFFFF), near-black (0x0001) or the key (0).
//
// classic/docs/DEVIATIONS.md, "Surfaces".
#pragma once

#include <classic/RelocatableBytes.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace verity::gfx {

struct PixelFormat {
    enum Storage : std::uint8_t { kLittleEndian = 0, kNative16 = 1, kMono = 2 };

    int bits_per_pixel = 0;
    std::uint32_t red_mask = 0;
    std::uint32_t green_mask = 0;
    std::uint32_t blue_mask = 0;
    Storage storage = kLittleEndian;

    bool operator==(const PixelFormat&) const = default;
    int BytesPerPixel() const { return bits_per_pixel / 8; }
};

#if defined(VERITY_MONO_SURFACES)
inline constexpr PixelFormat kFormatRgb565{16, 0xF800U, 0x07E0U, 0x001FU, PixelFormat::kMono};
#else
inline constexpr PixelFormat kFormatRgb565{16, 0xF800U, 0x07E0U, 0x001FU, PixelFormat::kNative16};
#endif
inline constexpr PixelFormat kFormatRgb555{16, 0x7C00U, 0x03E0U, 0x001FU};
inline constexpr PixelFormat kFormatBgr24{24, 0xFF0000U, 0x00FF00U, 0x0000FFU};
inline constexpr PixelFormat kFormatXrgb32{32, 0xFF0000U, 0x00FF00U, 0x0000FFU};

class PixelBuffer {
public:
    PixelBuffer() = default;
    PixelBuffer(int width, int height, PixelFormat format);
    // classic: a mono buffer whose every pixel counts as opaque (the display's primary surface and its back buffer,
    // which are never a keyed copy's source): an ink plane only, half the memory. Its opaque rows read all set, and
    // writes to them are dropped; Get gives white or near-black, never the key.
    struct OpaqueOnly {};
    PixelBuffer(int width, int height, PixelFormat format, OpaqueOnly);

    int width() const { return width_; }
    int height() const { return height_; }
    int pitch() const { return pitch_; }
    const PixelFormat& format() const { return format_; }
    bool empty() const { return width_ <= 0 || height_ <= 0; }
    bool mono() const { return format_.storage == PixelFormat::kMono; }

    // A row's bytes. A mono buffer has none in this form: see LockRaw.
    std::uint8_t* Row(int y) { return bytes_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(pitch_); }
    const std::uint8_t* Row(int y) const
    {
        return bytes_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(pitch_);
    }
    std::uint8_t* data() { return bytes_.data(); }

    // The raw stored value of one pixel (16, 24 or 32 bits, zero-extended) and its write.
    std::uint32_t Get(int x, int y) const;
    void Set(int x, int y, std::uint32_t value);

    // Fills the rectangle [left, right) x [top, bottom), clipped to the buffer, with a raw value.
    void Fill(int left, int top, int right, int bottom, std::uint32_t value);

    // A mono buffer's planes: `mono_pitch()` bytes a row, the leftmost pixel in a byte's top bit.
    int mono_pitch() const { return mono_pitch_; }
    // (Read afresh at every call: the planes are a relocatable block, which moves when memory is asked for.)
    std::uint8_t* InkRow(int y) { return mono_bytes_.data() + PlaneOffset(y); }
    const std::uint8_t* InkRow(int y) const { return mono_bytes_.data() + PlaneOffset(y); }
    bool opaque_only() const { return opaque_only_; }
    std::uint8_t* OpaqueRow(int y)
    {
        return opaque_only_ ? mono_bytes_.data() + plane_bytes_ : InkRow(y) + plane_bytes_;
    }
    const std::uint8_t* OpaqueRow(int y) const
    {
        return opaque_only_ ? mono_bytes_.data() + plane_bytes_ : InkRow(y) + plane_bytes_;
    }

    // A locked area as 16-bit 565 pixels in the processor's byte order (TDx_DrawSurface::Lock): for a mono buffer a
    // copy of the area, written back (dithered) by UnlockRaw; for others the buffer's own rows. Returns the first
    // pixel; `pitch` gets the bytes a row.
    std::uint8_t* LockRaw(int left, int top, int right, int bottom, int& pitch);
    void UnlockRaw();

private:
    // Row y's offset in a plane. Both factors fit 16 bits (a plane row is at most a few hundred bytes), so the 68000
    // multiplies them with one MULU.W instead of calling the library's 32-bit multiply (__mulsi3), which the profile
    // showed taking a quarter of a busy map's frame through every Get, Set and blit row.
    std::size_t PlaneOffset(int y) const
    {
        return static_cast<std::size_t>(static_cast<unsigned>(static_cast<std::uint16_t>(y)) *
                                        static_cast<std::uint16_t>(mono_pitch_));
    }

    int width_ = 0;
    int height_ = 0;
    int pitch_ = 0;
    int mono_pitch_ = 0;
    std::size_t plane_bytes_ = 0;
    bool opaque_only_ = false;
    PixelFormat format_{};
    std::vector<std::uint8_t> bytes_;
    ::classic::RelocatableBytes mono_bytes_; // a mono buffer's planes
    // A mono buffer's locked area (LockRaw).
    std::vector<std::uint16_t> locked_;
    int locked_left_ = 0;
    int locked_top_ = 0;
    int locked_width_ = 0;
    int locked_height_ = 0;
};

} // namespace verity::gfx
