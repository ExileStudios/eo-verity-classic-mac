#include <classic/MonoBitmap.h>

#include <verity/gfx/Convert.h>
#include <verity/res/Dib.h>

#include <algorithm>
#include <cstring>

namespace classic {

namespace {

constexpr std::size_t kBlobHeaderSize = 12;
constexpr std::uint16_t kHasMask = 0x0001;

std::uint16_t ReadBig16(const std::uint8_t* bytes)
{
    return static_cast<std::uint16_t>((bytes[0] << 8) | bytes[1]);
}

std::shared_ptr<verity::gfx::PixelBuffer> FromBlob(std::span<const std::uint8_t> data)
{
    const int width = ReadBig16(data.data() + 4);
    const int height = ReadBig16(data.data() + 6);
    const std::size_t row_bytes = ReadBig16(data.data() + 8);
    const bool has_mask = (ReadBig16(data.data() + 10) & kHasMask) != 0;
    const std::size_t plane = row_bytes * static_cast<std::size_t>(height);
    if (width <= 0 || height <= 0 || data.size() < kBlobHeaderSize + plane * (has_mask ? 2 : 1))
        return nullptr;
    auto pixels = std::make_shared<verity::gfx::PixelBuffer>(width, height, verity::gfx::kFormatRgb565);
    const std::size_t copy = std::min(row_bytes, static_cast<std::size_t>(pixels->mono_pitch()));
    const std::uint8_t* image = data.data() + kBlobHeaderSize;
    const std::uint8_t* mask = image + plane;
    for (int y = 0; y < height; ++y) {
        std::uint8_t* ink = pixels->InkRow(y);
        std::uint8_t* opaque = pixels->OpaqueRow(y);
        const std::uint8_t* image_row = image + static_cast<std::size_t>(y) * row_bytes;
        if (has_mask) {
            const std::uint8_t* mask_row = mask + static_cast<std::size_t>(y) * row_bytes;
            for (std::size_t i = 0; i < copy; ++i) {
                // A key pixel has no ink (PixelBuffer::Set's rule).
                opaque[i] = mask_row[i];
                ink[i] = static_cast<std::uint8_t>(image_row[i] & mask_row[i]);
            }
        } else {
            std::memcpy(ink, image_row, copy);
            std::memset(opaque, 0xFF, copy);
        }
    }
    return pixels;
}

std::shared_ptr<verity::gfx::PixelBuffer> FromDib(std::span<const std::uint8_t> data)
{
    verity::res::DibImage image;
    if (verity::res::ParsePackedDib(data, image) != verity::res::DibError::None)
        return nullptr;
    // The DIB's own format, as Graphics.cpp's FormatOf gives it.
    const verity::gfx::PixelFormat format =
        image.bits_per_pixel == 24
            ? verity::gfx::kFormatBgr24
            : verity::gfx::PixelFormat{image.bits_per_pixel, image.red_mask, image.green_mask, image.blue_mask};
    const int bytes = image.bits_per_pixel / 8;
    auto pixels = std::make_shared<verity::gfx::PixelBuffer>(image.width, image.height, verity::gfx::kFormatRgb565);
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x) {
            const std::uint8_t* p = image.Pixel(x, y);
            std::uint32_t raw = 0;
            for (int i = bytes - 1; i >= 0; --i)
                raw = (raw << 8) | p[i];
            pixels->Set(x, y,
                        verity::gfx::FromColorRef(verity::gfx::ToColorRef(raw, format), verity::gfx::kFormatRgb565));
        }
    return pixels;
}

} // namespace

std::shared_ptr<verity::gfx::PixelBuffer> MonoBitmap(std::span<const std::uint8_t> data)
{
    if (data.size() >= kBlobHeaderSize && std::memcmp(data.data(), "E1B1", 4) == 0)
        return FromBlob(data);
    if (data.empty())
        return nullptr;
    return FromDib(data);
}

} // namespace classic
