// The map's ground kept between passes (shim/classic/MapCull.h): a picture of the shown rectangle's floor tiles and
// shadows, put back where the view has moved it, so the game's ground loops draw only what a scroll uncovered.
#include <classic/RenderBudget.h>

#include <verity/gfx/Blit.h>
#include <verity/gfx/PixelBuffer.h>

#include <algorithm>
#include <cstdlib>
#include <memory>

namespace classic {

namespace {

struct Ground {
    std::unique_ptr<verity::gfx::PixelBuffer> picture; // the shown rectangle's ground, as the last pass left it
    bool valid = false;
    bool holes = false;    // a tile or shadow was missing when it was kept: the next pass draws it all again
    bool animated = false; // its tiles animate: the tile frame is part of what it shows
    int origin_x = 0;      // where tile 0,0 landed when it was kept
    int origin_y = 0;
    int map_id = 0;
    int tile_frame = 0;
    bool shadows = false;
    short rect[4] = {}; // the rectangle it covers: the shown one and a margin round it
    short shown[4] = {}; // the shown rectangle, put back in MapCull at EndGround
    // This pass.
    bool widened = false; // MapCull's rectangle holds the margin until EndGround
    bool using_ = false;  // BeginGround found the picture usable
    bool underlay = false; // the picture went under a whole pass, to stand in for tiles not loaded yet
    bool drawing = false; // the game's loops ran (whole or strips)
    bool complete = true; // no tile or shadow was missing
    int dx = 0;           // how far the view moved since the picture was kept
    int dy = 0;
    int next_origin_x = 0;
    int next_origin_y = 0;
    int next_map_id = 0;
    int next_tile_frame = 0;
    bool next_shadows = false;
};

Ground& State()
{
    static Ground ground;
    return ground;
}

// The kept picture, moved with the view, onto the shown rectangle.
void Paste(verity::gfx::PixelBuffer& frame, const Ground& g, int width, int height)
{
    const MapCulling& cull = MapCull();
    const int left = std::max(0, -g.dx);
    const int top = std::max(0, -g.dy);
    const int right = std::min(width, width - g.dx);
    const int bottom = std::min(height, height - g.dy);
    verity::gfx::Copy(frame, cull.left + left + g.dx, cull.top + top + g.dy, *g.picture,
                      verity::gfx::Rect{left, top, right, bottom}, std::nullopt);
}

// The margin kept round the shown rectangle, inside the game's view (frame 9,8 to 629,308): a scroll uncovers ground
// the picture already holds, so a strip whose tiles were let go (GameMemory.cpp) shows the last picture of them, not
// black, and the loops draw only the margin's outer edge, off the screen.
constexpr short kMarginX = 64;
constexpr short kMarginY = 32;
constexpr short kView[4] = {9, 8, 629, 308};

// MapCull's rectangle widened to the margin for the ground loops (the shown one kept in g.shown).
void Widen(Ground& g, MapCulling& cull)
{
    g.shown[0] = cull.left;
    g.shown[1] = cull.top;
    g.shown[2] = cull.right;
    g.shown[3] = cull.bottom;
    cull.left = std::max<short>(kView[0], static_cast<short>(cull.left - kMarginX));
    cull.top = std::max<short>(kView[1], static_cast<short>(cull.top - kMarginY));
    cull.right = std::min<short>(kView[2], static_cast<short>(cull.right + kMarginX));
    cull.bottom = std::min<short>(kView[3], static_cast<short>(cull.bottom + kMarginY));
}

void Narrow(const Ground& g, MapCulling& cull)
{
    cull.left = g.shown[0];
    cull.top = g.shown[1];
    cull.right = g.shown[2];
    cull.bottom = g.shown[3];
}

} // namespace

// Map loading and drawing must share one cache, without a weak inline static on RetroPPC.
MinimapEdges& Edges()
{
    static constinit MinimapEdges edges;
    return edges;
}

bool BeginGround(verity::gfx::PixelBuffer& frame, int origin_x, int origin_y, int map_id, int tile_frame, bool shadows)
{
    Ground& g = State();
    MapCulling& cull = MapCull();
    g.using_ = false;
    g.underlay = false;
    g.drawing = true;
    g.complete = true;
    g.next_origin_x = origin_x;
    g.next_origin_y = origin_y;
    g.next_map_id = map_id;
    g.next_tile_frame = tile_frame;
    g.next_shadows = shadows;
    cull.strips = -1;
    g.widened = false;
    if (!cull.active || !frame.mono() || frame.width() != 640 || frame.height() != 480)
        return true;
    Widen(g, cull);
    g.widened = true;
    const int width = cull.right - cull.left;
    const int height = cull.bottom - cull.top;
    const bool same_rect = g.rect[0] == cull.left && g.rect[1] == cull.top && g.rect[2] == cull.right &&
                           g.rect[3] == cull.bottom;
    g.dx = origin_x - g.origin_x;
    g.dy = origin_y - g.origin_y;
    if (!g.valid || !same_rect || g.map_id != map_id || g.shadows != shadows ||
        (g.animated && g.tile_frame != tile_frame) || std::abs(g.dx) >= width || std::abs(g.dy) >= height)
        return true;
    if (g.holes) {
        // Some tiles were not loaded when it was kept (after a release of the map's graphics they come back a few
        // at a time): the loops draw it all, over the picture, so what is still missing shows as it was, not black.
        Paste(frame, g, width, height);
        g.underlay = true;
        return true;
    }
    g.using_ = true;
    if (g.dx == 0 && g.dy == 0) {
        g.drawing = false;
        return false;
    }
    // The strips the move uncovered: a column on the side it came from, and a row across the whole width.
    short count = 0;
    if (g.dx > 0) {
        const short s[4] = {cull.left, cull.top, static_cast<short>(cull.left + g.dx), cull.bottom};
        std::copy(s, s + 4, cull.strip[count++]);
    } else if (g.dx < 0) {
        const short s[4] = {static_cast<short>(cull.right + g.dx), cull.top, cull.right, cull.bottom};
        std::copy(s, s + 4, cull.strip[count++]);
    }
    if (g.dy > 0) {
        const short s[4] = {cull.left, cull.top, cull.right, static_cast<short>(cull.top + g.dy)};
        std::copy(s, s + 4, cull.strip[count++]);
    } else if (g.dy < 0) {
        const short s[4] = {cull.left, static_cast<short>(cull.bottom + g.dy), cull.right, cull.bottom};
        std::copy(s, s + 4, cull.strip[count++]);
    }
    cull.strips = count;
    return true;
}

bool EndGround(verity::gfx::PixelBuffer& frame, bool animated)
{
    Ground& g = State();
    MapCulling& cull = MapCull();
    cull.strips = -1;
    if (!g.widened || !cull.active || !frame.mono() || frame.width() != 640 || frame.height() != 480) {
        if (g.widened)
            Narrow(g, cull);
        g.widened = false;
        g.valid = false;
        return animated;
    }
    const int width = cull.right - cull.left;
    const int height = cull.bottom - cull.top;
    if (g.using_) // over all but the strips (the strips' tiles drew whole, past them)
        Paste(frame, g, width, height);
    if (g.drawing) {
        g.animated = g.using_ ? (g.animated || animated) : animated;
        // Kept even with tiles missing: an underlay for the next pass, which draws it all again.
        g.holes = !g.complete;
        if (!g.picture || g.picture->width() != width || g.picture->height() != height)
            g.picture = std::make_unique<verity::gfx::PixelBuffer>(width, height, frame.format(),
                                                                   verity::gfx::PixelBuffer::OpaqueOnly{});
        verity::gfx::Copy(*g.picture, 0, 0, frame, verity::gfx::Rect{cull.left, cull.top, cull.right, cull.bottom},
                          std::nullopt);
        g.valid = true;
        g.origin_x = g.next_origin_x;
        g.origin_y = g.next_origin_y;
        g.map_id = g.next_map_id;
        g.tile_frame = g.next_tile_frame;
        g.shadows = g.next_shadows;
        g.rect[0] = cull.left;
        g.rect[1] = cull.top;
        g.rect[2] = cull.right;
        g.rect[3] = cull.bottom;
    }
    Narrow(g, cull);
    g.widened = false;
    return g.animated;
}

void GroundIncomplete()
{
    State().complete = false;
}

void InvalidateGround()
{
    State().valid = false;
}

} // namespace classic
