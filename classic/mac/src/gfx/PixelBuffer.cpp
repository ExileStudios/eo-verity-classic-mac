// verity::gfx::PixelBuffer for the classic Mac (shim/verity/gfx/PixelBuffer.h), in place of
// platform/src/gfx/PixelBuffer.cpp: little-endian DIBs, native display pixels and mono planes.
#include <verity/gfx/PixelBuffer.h>

#include "MonoDither.h"

#if defined(VERITY_MONO_SURFACES)
#include <classic/MonoText.h>
#endif

#include <algorithm>
#include <cstring>

#if defined(VERITY_MONO_SURFACES)
classic::MonoTextInk::MonoTextInk(std::uint32_t raw) : keyed(raw == 0)
{
    for (int y = 0; y < 4; ++y)
        pattern[y] = MonoInkByte(raw, y);
}
#endif

namespace verity::gfx {

namespace {
// Rows are DWORD aligned, as DirectDraw system-memory surfaces and GDI DIB sections are.
constexpr int kRowAlignment = 4;
constexpr int kBitsPerByte = 8;
constexpr std::uint32_t kByteMask = 0xFFU;

// What Get reads for a mono pixel, from its two plane bits.
inline std::uint16_t MonoValue(std::uint8_t ink, std::uint8_t opaque)
{
    if (!opaque)
        return 0;
    return static_cast<std::uint16_t>(ink ? classic::kMonoBlack : classic::kMonoWhite);
}
} // namespace

PixelBuffer::PixelBuffer(int width, int height, PixelFormat format)
    : width_(std::max(width, 0)), height_(std::max(height, 0)), format_(format)
{
    const int row_bytes = width_ * format_.BytesPerPixel();
    pitch_ = (row_bytes + kRowAlignment - 1) / kRowAlignment * kRowAlignment;
    if (mono()) {
        // Two planes of whole 16-bit words a row: QuickDraw's BitMap rowBytes rule, so a plane row can be copied to
        // the screen as it is.
        mono_pitch_ = (width_ + 15) / 16 * 2;
        plane_bytes_ = static_cast<std::size_t>(mono_pitch_) * static_cast<std::size_t>(height_);
        // Two bytes more: the blitter reads a byte pair at a row's last byte.
        mono_bytes_.assign(2 * plane_bytes_ + 2, 0);
    } else {
        bytes_.assign(static_cast<std::size_t>(pitch_) * static_cast<std::size_t>(height_), 0);
    }
}

PixelBuffer::PixelBuffer(int width, int height, PixelFormat format, OpaqueOnly) : PixelBuffer(0, 0, format)
{
    width_ = std::max(width, 0);
    height_ = std::max(height, 0);
    pitch_ = (width_ * format_.BytesPerPixel() + kRowAlignment - 1) / kRowAlignment * kRowAlignment;
    if (!mono()) {
        bytes_.assign(static_cast<std::size_t>(pitch_) * static_cast<std::size_t>(height_), 0);
        return;
    }
    // The ink plane, then one opaque row (all set) that every row's OpaqueRow reads, and the blitter's two bytes.
    opaque_only_ = true;
    mono_pitch_ = (width_ + 15) / 16 * 2;
    plane_bytes_ = static_cast<std::size_t>(mono_pitch_) * static_cast<std::size_t>(height_);
    mono_bytes_.assign(plane_bytes_ + static_cast<std::size_t>(mono_pitch_) + 2, 0);
    std::memset(mono_bytes_.data() + plane_bytes_, 0xFF, mono_bytes_.size() - plane_bytes_);
}

std::uint32_t PixelBuffer::Get(int x, int y) const
{
    if (mono()) {
        const std::uint8_t bit = static_cast<std::uint8_t>(0x80U >> (x & 7));
        if (!(OpaqueRow(y)[x >> 3] & bit))
            return 0;
        return (InkRow(y)[x >> 3] & bit) ? classic::kMonoBlack : classic::kMonoWhite;
    }
    const std::uint8_t* p = Row(y) + static_cast<std::ptrdiff_t>(x) * format_.BytesPerPixel();
    switch (format_.bits_per_pixel) {
    case 16:
        if (format_.storage == PixelFormat::kNative16) {
            std::uint16_t value;
            std::memcpy(&value, p, sizeof value);
            return value;
        }
        return static_cast<std::uint32_t>(p[0] | (p[1] << kBitsPerByte));
    case 24:
        return static_cast<std::uint32_t>(p[0] | (p[1] << kBitsPerByte) | (p[2] << (2 * kBitsPerByte)));
    case 32:
        if (format_.storage == PixelFormat::kNative32) {
            std::uint32_t value;
            std::memcpy(&value, p, sizeof value);
            return value;
        }
        return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << kBitsPerByte) |
               (static_cast<std::uint32_t>(p[2]) << (2 * kBitsPerByte)) |
               (static_cast<std::uint32_t>(p[3]) << (3 * kBitsPerByte));
    default:
        return 0;
    }
}

void PixelBuffer::Set(int x, int y, std::uint32_t value)
{
    if (mono()) {
        const std::uint8_t bit = static_cast<std::uint8_t>(0x80U >> (x & 7));
        std::uint8_t& opaque = OpaqueRow(y)[x >> 3];
        std::uint8_t& ink = InkRow(y)[x >> 3];
        // 0, the colour key, is transparent on a surface with a mask. A one-plane surface (opaque only: the display,
        // the back buffer, window backgrounds) is never a keyed copy's source, so there 0 is what it draws: black
        // (the game's black text and fills, which came out white).
        if (value == 0 && !opaque_only_) {
            opaque &= static_cast<std::uint8_t>(~bit);
            ink &= static_cast<std::uint8_t>(~bit);
            return;
        }
        if (value == 0) {
            ink |= bit;
            return;
        }
        opaque |= bit;
        if (classic::MonoInk(value, x, y))
            ink |= bit;
        else
            ink &= static_cast<std::uint8_t>(~bit);
        return;
    }
    std::uint8_t* p = Row(y) + static_cast<std::ptrdiff_t>(x) * format_.BytesPerPixel();
    if (format_.storage == PixelFormat::kNative16) {
        const auto word = static_cast<std::uint16_t>(value);
        std::memcpy(p, &word, sizeof word);
        return;
    }
    if (format_.storage == PixelFormat::kNative32) {
        std::memcpy(p, &value, sizeof value);
        return;
    }
    const int bytes = format_.BytesPerPixel();
    for (int i = 0; i < bytes; ++i)
        p[i] = static_cast<std::uint8_t>((value >> (kBitsPerByte * i)) & kByteMask);
}

void PixelBuffer::Fill(int left, int top, int right, int bottom, std::uint32_t value)
{
    left = std::max(left, 0);
    top = std::max(top, 0);
    right = std::min(right, width_);
    bottom = std::min(bottom, height_);
    if (left >= right || top >= bottom)
        return;
    if (mono()) {
        // Whole bytes at once: the dither repeats every 4 columns, so one byte's pattern holds for a whole row.
        const int first = left >> 3;
        const int last = (right - 1) >> 3;
        const auto left_mask = static_cast<std::uint8_t>(0xFFU >> (left & 7));
        const auto right_mask = static_cast<std::uint8_t>(0xFFU << (7 - ((right - 1) & 7)));
        for (int y = top; y < bottom; ++y) {
            const std::uint8_t opaque = value || opaque_only_ ? 0xFF : 0x00;
            // 0 on a one-plane surface is black (Set).
            const std::uint8_t ink = value ? classic::MonoInkByte(value, y) : (opaque_only_ ? 0xFF : 0x00);
            std::uint8_t* ink_row = InkRow(y);
            std::uint8_t* opaque_row = OpaqueRow(y);
            for (int i = first; i <= last; ++i) {
                std::uint8_t mask = 0xFF;
                if (i == first)
                    mask &= left_mask;
                if (i == last)
                    mask &= right_mask;
                ink_row[i] = static_cast<std::uint8_t>((ink_row[i] & ~mask) | (ink & mask));
                opaque_row[i] = static_cast<std::uint8_t>((opaque_row[i] & ~mask) | (opaque & mask));
            }
        }
        return;
    }
    // Use Set once for the surface's storage order, then double the completed span and copy that row.
    const int bytes = format_.BytesPerPixel();
    const int size = (right - left) * bytes;
    if (!size)
        return;
    Set(left, top, value);
    auto* first = Row(top) + left * bytes;
    for (int done = bytes; done < size; done *= 2)
        std::memcpy(first + done, first, std::min(size - done, done));
    for (int y = top + 1; y < bottom; ++y)
        std::memcpy(Row(y) + left * bytes, first, size);
}

std::uint8_t* PixelBuffer::LockRaw(int left, int top, int right, int bottom, int& pitch)
{
    if (!mono()) {
        pitch = pitch_;
        return Row(top) + static_cast<std::ptrdiff_t>(left) * format_.BytesPerPixel();
    }
    locked_left_ = left;
    locked_top_ = top;
    locked_width_ = right - left;
    locked_height_ = bottom - top;
    locked_.resize(static_cast<std::size_t>(locked_width_) * static_cast<std::size_t>(locked_height_));
    // Get's values, read from the planes a row at a time (the game's alpha blends lock every frame).
    std::uint16_t* out = locked_.data();
    for (int y = top; y < bottom; ++y) {
        const std::uint8_t* ink = InkRow(y);
        const std::uint8_t* opaque = OpaqueRow(y);
        for (int x = left; x < right; ++x) {
            const auto bit = static_cast<std::uint8_t>(0x80U >> (x & 7));
            *out++ = MonoValue(ink[x >> 3] & bit, opaque[x >> 3] & bit);
        }
    }
    pitch = locked_width_ * 2;
    return reinterpret_cast<std::uint8_t*>(locked_.data());
}

void PixelBuffer::UnlockRaw()
{
    if (!mono() || locked_.empty())
        return;
    const std::uint16_t* in = locked_.data();
    for (int y = locked_top_; y < locked_top_ + locked_height_; ++y) {
        const std::uint8_t* ink = InkRow(y);
        const std::uint8_t* opaque = OpaqueRow(y);
        for (int x = locked_left_; x < locked_left_ + locked_width_; ++x) {
            const std::uint16_t value = *in++;
            const auto bit = static_cast<std::uint8_t>(0x80U >> (x & 7));
            // An unchanged pixel keeps its bits: re-dithering what was already dithered would shift it.
            if (value != MonoValue(ink[x >> 3] & bit, opaque[x >> 3] & bit))
                Set(x, y, value);
        }
    }
    locked_.clear();
    locked_.shrink_to_fit();
}

} // namespace verity::gfx
