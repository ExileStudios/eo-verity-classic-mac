// The small-memory build's bitmaps (VERITY_MONO_SURFACES): a TBitmap loaded from a graphics library keeps its pixels
// as the mono surfaces do, an ink plane and an opaque plane (verity/gfx/PixelBuffer.h), an eighth of the 16-bit
// size. classic/patches/platform-src-legacy-Graphics.cpp.patch calls it from TBitmap::LoadFromResourceID.
// classic/docs/DEVIATIONS.md, "Files".
#pragma once

#include <verity/gfx/PixelBuffer.h>

#include <cstdint>
#include <memory>
#include <span>

namespace classic {

// The bitmap in `data` as a mono buffer: an 'E1B1' blob from the SE data pack (already dithered; its planes are
// copied as they are), or a packed DIB, converted pixel by pixel as drawing it would (the colour key stays the key,
// every other colour is dithered at its place). Null when `data` is neither.
std::shared_ptr<verity::gfx::PixelBuffer> MonoBitmap(std::span<const std::uint8_t> data);

} // namespace classic
