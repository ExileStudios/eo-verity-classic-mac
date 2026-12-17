#pragma once

#include <verity/gfx/Blit.h>

namespace verity::gfx {

// No alpha selects HalfBlendBlt, whose rounding differs from AlphaBlt at 128.
void Blend565(PixelBuffer& dest, int x, int y, const PixelBuffer& source, Rect from, std::optional<int> alpha = {});

} // namespace verity::gfx
