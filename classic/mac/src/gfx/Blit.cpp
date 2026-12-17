// verity::gfx's blits for the classic Mac, in place of platform/src/gfx/Blit.cpp: Verity's code as it is, plus the
// mono surfaces (shim/verity/gfx/PixelBuffer.h). Mono to mono copies whole bytes of both planes; anything else with
// a mono side goes pixel by pixel through Get and Set, which is Verity's own general path. Marked "classic:" below.
#include <verity/gfx/Blit.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>
#if defined(VERITY_TRACE)
#include <cstdio>
#include <string>
#endif

namespace verity::gfx {

namespace {

// classic: 8 bits of a plane row starting at bit `bit` (the leftmost pixel in the result's top bit).
inline std::uint8_t BitsAt(const std::uint8_t* row, int bit)
{
    const int byte = bit >> 3;
    const unsigned pair = (static_cast<unsigned>(row[byte]) << 8) | row[byte + 1];
    return static_cast<std::uint8_t>((pair << (bit & 7)) >> 8);
}

// classic: Copy between two mono buffers, a byte of each plane at a time. Keyed, the source's opaque plane is the
// mask (the key is black, 0x0000: PixelBuffer.h); unkeyed, both planes are copied as they are.
void CopyMono(PixelBuffer& dest, int x, int y, const PixelBuffer& source, const Rect& source_rect, bool keyed,
              int coverage = 4)
{
    const int width = source_rect.Width();
    if (width <= 0)
        return;
    if (coverage == 4 && &dest != &source && ((x | source_rect.left | width) & 7) == 0 &&
        (source.opaque_only() || (!keyed && !dest.opaque_only()))) {
        const std::size_t size = static_cast<std::size_t>(width >> 3);
        const bool presenting = width == 640 && source_rect.Height() == 480 && dest.opaque_only();
        for (int row = 0; row < source_rect.Height(); ++row) {
            const int sy = source_rect.top + row;
            const int dy = y + row;
            auto* output = dest.InkRow(dy) + (x >> 3);
            const auto* input = source.InkRow(sy) + (source_rect.left >> 3);
            if (presenting && std::memcmp(output, input, size) == 0)
                continue;
            std::memcpy(output, input, size);
            if (!dest.opaque_only())
                std::memcpy(dest.OpaqueRow(dy) + (x >> 3), source.OpaqueRow(sy) + (source_rect.left >> 3), size);
        }
        return;
    }
    const int first = x >> 3;
    const int last = (x + width - 1) >> 3;
    const auto left_mask = static_cast<std::uint8_t>(0xFFU >> (x & 7));
    const auto right_mask = static_cast<std::uint8_t>(0xFFU << (7 - ((x + width - 1) & 7)));
    // The source bit under dest byte `first`'s top bit (may be before the rect: masked off).
    const int shift = source_rect.left - (x & 7);
    constexpr std::uint8_t stipple[5][2] = {{0, 0}, {0xAA, 0}, {0xAA, 0x55}, {0xFF, 0x55}, {0xFF, 0xFF}};
    for (int row = 0; row < source_rect.Height(); ++row) {
        const std::uint8_t* source_ink = source.InkRow(source_rect.top + row);
        const std::uint8_t* source_opaque = source.OpaqueRow(source_rect.top + row);
        std::uint8_t* ink = dest.InkRow(y + row);
        std::uint8_t* opaque = dest.OpaqueRow(y + row);
        const auto pattern = stipple[coverage][(y + row) & 1];
        if (keyed && dest.opaque_only() && ((x | source_rect.left | width) & 15) == 0) {
            const auto mask_word = static_cast<std::uint16_t>(pattern * 0x0101U);
            const int start = source_rect.left >> 3;
            const std::uint32_t mask_pair = (static_cast<std::uint32_t>(mask_word) << 16) | mask_word;
            int i = 0;
            for (; i + 4 <= (width >> 3); i += 4) {
                std::uint32_t bits, mask, dst;
                std::memcpy(&bits, source_ink + start + i, 4);
                std::memcpy(&mask, source_opaque + start + i, 4);
                std::memcpy(&dst, ink + first + i, 4);
                dst ^= (dst ^ bits) & mask & mask_pair;
                std::memcpy(ink + first + i, &dst, 4);
            }
            if (i < (width >> 3)) {
                std::uint16_t bits, mask, dst;
                std::memcpy(&bits, source_ink + start + i, 2);
                std::memcpy(&mask, source_opaque + start + i, 2);
                std::memcpy(&dst, ink + first + i, 2);
                mask &= mask_word;
                dst ^= (dst ^ bits) & mask;
                std::memcpy(ink + first + i, &dst, 2);
            }
            continue;
        }
        for (int i = first; i <= last; ++i) {
            std::uint8_t mask = pattern;
            if (i == first)
                mask &= left_mask;
            if (i == last)
                mask &= right_mask;
            const int bit = shift + (i - first) * 8;
            std::uint8_t in_ink;
            std::uint8_t in_opaque;
            if (bit >= 0) {
                in_ink = BitsAt(source_ink, bit);
                in_opaque = BitsAt(source_opaque, bit);
            } else {
                // Only the first byte can start before the row; its bits there are masked off.
                in_ink = static_cast<std::uint8_t>(source_ink[0] >> -bit);
                in_opaque = static_cast<std::uint8_t>(source_opaque[0] >> -bit);
            }
            if (keyed)
                mask &= in_opaque;
            else if (dest.opaque_only())
                in_ink = static_cast<std::uint8_t>(in_ink | ~in_opaque); // a plain copy's black (the key) is black
            ink[i] = static_cast<std::uint8_t>((ink[i] & ~mask) | (in_ink & mask));
            if (dest.opaque_only())
                continue; // its one opaque row stays all set
            if (keyed)
                opaque[i] = static_cast<std::uint8_t>(opaque[i] | mask);
            else
                opaque[i] = static_cast<std::uint8_t>((opaque[i] & ~mask) | (in_opaque & mask));
        }
    }
}

// One pixel of `Pixel`'s size at `bytes` (rows are byte arrays; memcpy reads and writes it whatever the alignment).
template <typename Pixel> Pixel Load(const std::uint8_t* bytes)
{
    Pixel value;
    std::memcpy(&value, bytes, sizeof value);
    return value;
}

template <typename Pixel> void StoreAt(std::uint8_t* bytes, Pixel value)
{
    std::memcpy(bytes, &value, sizeof value);
}

// Copy's colour-keyed rows, for 16- and 32-bit pixels.
template <typename Pixel>
void CopyKeyed(PixelBuffer& dest, int x, int y, const PixelBuffer& source, const Rect& source_rect, ColorKey key)
{
    const int width = source_rect.Width();
    for (int row = 0; row < source_rect.Height(); ++row) {
        const std::uint8_t* in = source.Row(source_rect.top + row) + source_rect.left * sizeof(Pixel);
        std::uint8_t* out = dest.Row(y + row) + x * sizeof(Pixel);
        for (int column = 0; column < width; ++column) {
            const Pixel value = Load<Pixel>(in + column * sizeof(Pixel));
            if (!key.Matches(value))
                StoreAt<Pixel>(out + column * sizeof(Pixel), value);
        }
    }
}

// Stretch's rows for 16- and 32-bit pixels: the source column of each visible destination column is worked out once
// (the same nearest-pixel rule as the general loop), then each row is read through that map.
template <typename Pixel>
void StretchRows(PixelBuffer& dest, const Rect& dest_rect, const PixelBuffer& source, const Rect& source_rect,
                 const StretchOptions& options, const Rect& visible)
{
    const int dest_width = dest_rect.Width();
    const int dest_height = dest_rect.Height();
    const int count = visible.Width();
    // Kept between calls: a blit allocates nothing once the widest row has been seen.
    thread_local std::vector<int> columns;
    columns.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        int column = visible.left + i - dest_rect.left;
        if (options.mirror_left_right)
            column = dest_width - 1 - column;
        columns[static_cast<std::size_t>(i)] =
            source_rect.left + static_cast<int>(static_cast<long long>(column) * source_rect.Width() / dest_width);
    }
    for (int dy = visible.top; dy < visible.bottom; ++dy) {
        int row = dy - dest_rect.top;
        if (options.mirror_up_down)
            row = dest_height - 1 - row;
        const int sy =
            source_rect.top + static_cast<int>(static_cast<long long>(row) * source_rect.Height() / dest_height);
        const std::uint8_t* in = source.Row(sy);
        std::uint8_t* out = dest.Row(dy) + visible.left * sizeof(Pixel);
        if (options.key) {
            const ColorKey key = *options.key;
            for (int i = 0; i < count; ++i) {
                const Pixel value = Load<Pixel>(in + columns[static_cast<std::size_t>(i)] * sizeof(Pixel));
                if (!key.Matches(value))
                    StoreAt<Pixel>(out + i * sizeof(Pixel), value);
            }
        } else {
            for (int i = 0; i < count; ++i)
                StoreAt<Pixel>(out + i * sizeof(Pixel),
                               Load<Pixel>(in + columns[static_cast<std::size_t>(i)] * sizeof(Pixel)));
        }
    }
}

#if defined(VERITY_TRACE)
// classic: test runs: the copies that take the pixel-by-pixel path, by kind, for the profile's ten-second report.
struct SlowCopy {
    std::uint32_t kind; // source bits << 24 | dest bits << 16 | keyed << 8 | key low byte
    std::uint32_t key_high;
    int calls;
    long pixels;
};
SlowCopy g_slow[8];

void NoteSlowCopy(const PixelBuffer& dest, const PixelBuffer& source, const Rect& rect, std::optional<ColorKey> key)
{
    const std::uint32_t kind = (static_cast<std::uint32_t>(source.format().bits_per_pixel) << 24) |
                               (static_cast<std::uint32_t>(dest.format().bits_per_pixel) << 16) |
                               (key ? 0x100U : 0U) | (key ? key->low & 0xFFU : 0U);
    const std::uint32_t high = key ? key->high : 0;
    for (SlowCopy& slow : g_slow) {
        if (slow.calls == 0 || (slow.kind == kind && slow.key_high == high)) {
            slow.kind = kind;
            slow.key_high = high;
            ++slow.calls;
            slow.pixels += static_cast<long>(rect.Width()) * rect.Height();
            return;
        }
    }
}
#endif

} // namespace

#if defined(VERITY_TRACE)
std::string TakeSlowCopies()
{
    std::string line;
    char text[64];
    for (SlowCopy& slow : g_slow) {
        if (slow.calls == 0)
            break;
        std::snprintf(text, sizeof text, " %lx/%lx:%d=%ldpx", static_cast<unsigned long>(slow.kind),
                      static_cast<unsigned long>(slow.key_high), slow.calls, slow.pixels);
        line += text;
        slow = SlowCopy{};
    }
    return line;
}
#endif

Rect Bounds(const PixelBuffer& buffer)
{
    return Rect{0, 0, buffer.width(), buffer.height()};
}

bool Contains(const PixelBuffer& buffer, const Rect& rect)
{
    return rect.left >= 0 && rect.top >= 0 && rect.left <= rect.right && rect.top <= rect.bottom &&
           rect.right <= buffer.width() && rect.bottom <= buffer.height();
}

Rect Intersect(const Rect& a, const Rect& b)
{
    Rect r{std::max(a.left, b.left), std::max(a.top, b.top), std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
    if (r.Empty())
        return Rect{};
    return r;
}

void Copy(PixelBuffer& dest, int x, int y, const PixelBuffer& source, const Rect& source_rect,
          std::optional<ColorKey> key)
{
    // classic: mono buffers.
    const bool black_key = key && key->low == 0 && key->high == 0;
    if (dest.mono() && source.mono() && (!key || black_key)) {
        CopyMono(dest, x, y, source, source_rect, black_key);
        return;
    }
    const bool any_mono = dest.mono() || source.mono();
#if defined(VERITY_TRACE)
    if (any_mono)
        NoteSlowCopy(dest, source, source_rect, key);
#endif
    const int bytes = source.format().BytesPerPixel();
    const int width = source_rect.Width();
    for (int row = 0; row < source_rect.Height(); ++row) {
        const int sy = source_rect.top + row;
        const int dy = y + row;
        if (any_mono) {
            for (int column = 0; column < width; ++column) {
                const std::uint32_t value = source.Get(source_rect.left + column, sy);
                if (!key || !key->Matches(value))
                    dest.Set(x + column, dy, value);
            }
            continue;
        }
        if (!key) {
            std::memcpy(dest.Row(dy) + static_cast<std::ptrdiff_t>(x) * bytes,
                        source.Row(sy) + static_cast<std::ptrdiff_t>(source_rect.left) * bytes,
                        static_cast<std::size_t>(width) * static_cast<std::size_t>(bytes));
            continue;
        }
        if (row == 0 && dest.format().BytesPerPixel() == bytes && (bytes == 2 || bytes == 4)) {
            if (bytes == 2)
                CopyKeyed<std::uint16_t>(dest, x, y, source, source_rect, *key);
            else
                CopyKeyed<std::uint32_t>(dest, x, y, source, source_rect, *key);
            return;
        }
        for (int column = 0; column < width; ++column) {
            const std::uint32_t value = source.Get(source_rect.left + column, sy);
            if (!key->Matches(value))
                dest.Set(x + column, dy, value);
        }
    }
}

void Stretch(PixelBuffer& dest, const Rect& dest_rect, const PixelBuffer& source, const Rect& source_rect,
             const StretchOptions& options, const Rect& clip)
{
    const int dest_width = dest_rect.Width();
    const int dest_height = dest_rect.Height();
    if (dest_width <= 0 || dest_height <= 0)
        return;
    const Rect visible = Intersect(Intersect(dest_rect, clip), Bounds(dest));
    if (visible.Empty())
        return;
    const int bytes = source.format().BytesPerPixel();
    // classic: mono buffers take the general loop below (Get and Set).
    const bool any_mono = dest.mono() || source.mono();
    if (!any_mono && &dest != &source && !options.mirror_left_right && !options.mirror_up_down &&
        source.format() == dest.format() && source_rect.Width() == dest_width && source_rect.Height() == dest_height) {
        const int sx = source_rect.left + visible.left - dest_rect.left;
        const int sy = source_rect.top + visible.top - dest_rect.top;
        Copy(dest, visible.left, visible.top, source, {sx, sy, sx + visible.Width(), sy + visible.Height()},
             options.key);
        return;
    }
    if (!any_mono && dest.format().BytesPerPixel() == bytes && bytes == 2) {
        StretchRows<std::uint16_t>(dest, dest_rect, source, source_rect, options, visible);
        return;
    }
    if (dest.format().BytesPerPixel() == bytes && bytes == 4) {
        StretchRows<std::uint32_t>(dest, dest_rect, source, source_rect, options, visible);
        return;
    }
    // classic: mono to mono (the game's mirrored sprites, every frame), plain or keyed on black: the planes' bits
    // directly, each destination column's source column worked out once per call, and no 64-bit arithmetic. On the
    // 68000 the general loop's per-pixel long long multiply and divide, and Get and Set's row multiplies, took half of
    // a map frame (the trace's profile: __mulsi3, __divdi3, __muldi3).
    const bool black_key = options.key && options.key->low == 0 && options.key->high == 0;
    if (dest.mono() && source.mono() && (!options.key || black_key) && visible.Width() <= 1024) {
        const int source_width = source_rect.Width();
        const int source_height = source_rect.Height();
        if (&dest != &source && !options.mirror_left_right && !options.mirror_up_down &&
            source_width == dest_width && source_height == dest_height) {
            const int sx = source_rect.left + visible.left - dest_rect.left;
            const int sy = source_rect.top + visible.top - dest_rect.top;
            CopyMono(dest, visible.left, visible.top, source,
                     {sx, sy, sx + visible.Width(), sy + visible.Height()}, black_key);
            return;
        }
        static short columns[1024];
        for (int dx = visible.left; dx < visible.right; ++dx) {
            int column = dx - dest_rect.left;
            if (options.mirror_left_right)
                column = dest_width - 1 - column;
            columns[dx - visible.left] = static_cast<short>(
                source_rect.left + (source_width == dest_width ? column : column * source_width / dest_width));
        }
        const bool opaque_only = dest.opaque_only();
        for (int dy = visible.top; dy < visible.bottom; ++dy) {
            int row = dy - dest_rect.top;
            if (options.mirror_up_down)
                row = dest_height - 1 - row;
            const int sy = source_rect.top + (source_height == dest_height ? row : row * source_height / dest_height);
            const std::uint8_t* in_ink = source.InkRow(sy);
            const std::uint8_t* in_opaque = source.OpaqueRow(sy);
            std::uint8_t* ink = dest.InkRow(dy);
            std::uint8_t* opaque = dest.OpaqueRow(dy);
            for (int dx = visible.left; dx < visible.right; ++dx) {
                const int sx = columns[dx - visible.left];
                const auto source_bit = static_cast<std::uint8_t>(0x80U >> (sx & 7));
                const bool is_opaque = (in_opaque[sx >> 3] & source_bit) != 0;
                if (black_key && !is_opaque)
                    continue;
                // A plain copy's key pixel is black on a one-plane surface (PixelBuffer::Set).
                const bool is_ink = (in_ink[sx >> 3] & source_bit) != 0 || (!is_opaque && opaque_only);
                const auto bit = static_cast<std::uint8_t>(0x80U >> (dx & 7));
                if (is_ink)
                    ink[dx >> 3] |= bit;
                else
                    ink[dx >> 3] &= static_cast<std::uint8_t>(~bit);
                if (opaque_only)
                    continue;
                if (is_opaque)
                    opaque[dx >> 3] |= bit;
                else
                    opaque[dx >> 3] &= static_cast<std::uint8_t>(~bit);
            }
        }
        return;
    }
    for (int dy = visible.top; dy < visible.bottom; ++dy) {
        int row = dy - dest_rect.top;
        if (options.mirror_up_down)
            row = dest_height - 1 - row;
        const int sy =
            source_rect.top + static_cast<int>(static_cast<long long>(row) * source_rect.Height() / dest_height);
        for (int dx = visible.left; dx < visible.right; ++dx) {
            int column = dx - dest_rect.left;
            if (options.mirror_left_right)
                column = dest_width - 1 - column;
            const int sx =
                source_rect.left + static_cast<int>(static_cast<long long>(column) * source_rect.Width() / dest_width);
            const std::uint32_t value = source.Get(sx, sy);
            if (options.key && options.key->Matches(value))
                continue;
            dest.Set(dx, dy, value);
        }
    }
}

} // namespace verity::gfx
