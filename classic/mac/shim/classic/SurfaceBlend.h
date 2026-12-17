#pragma once

#include <verity/gfx/Blit.h>

namespace verity::gfx {

#if !defined(VERITY_MONO_SURFACES)
// Opaque little-endian RGB555 DIB to native display pixels, with replicated low bits.
bool CopyRgb555(PixelBuffer& dest, int x, int y, const PixelBuffer& source);
#endif

// No alpha selects HalfBlendBlt, whose rounding differs from AlphaBlt at 128.
void Blend565(PixelBuffer& dest, int x, int y, const PixelBuffer& source, Rect from, std::optional<int> alpha = {});

} // namespace verity::gfx
