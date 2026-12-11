// The map's drawing, kept to what the screen shows of it. On a 512 x 342 screen the game's map view shows frame rows
// 54 to 215 of the 640 x 480 frame (classic/ScreenLayout.h), under half of the 620 x 300 the game draws every pass.
//
// Culling: while the game draws the map (BeginMapDraw ... EndMapDraw, the TMainForm.cpp patch), a copy onto the
// frame-sized drawing surface that falls wholly outside the shown rectangle is skipped (the TDxDraw.cpp and
// Gfx_game.cpp patches): it could never reach the screen. Copies that overlap it are drawn whole, as before. The host
// sets the rectangle for the game's screen of the compact layout and clears it otherwise.
//
// The ground (src/GroundCache.cpp): the floor tiles and their shadows, the bottom layer every pass draws first, are
// kept from the last pass as a picture of the shown rectangle. When the view has not moved the picture is put back and
// the game's ground loops are skipped; when it has scrolled the picture is put back moved, and the loops run culled to
// the strips the move uncovered (BeginGround ... EndGround). classic/docs/DEVIATIONS.md, "Screen".
#pragma once

namespace verity::gfx {
class PixelBuffer;
}

namespace classic {

struct MapCulling {
    bool drawing = false; // inside the game's map pass
    bool active = false;  // the host shows only part of the map's view
    short left = 0;       // the shown rectangle, frame coordinates
    short top = 0;
    short right = 0;
    short bottom = 0;
    // While the ground is drawn for a scrolled view: the uncovered strips (0 to 2), the only places drawn.
    short strips = -1; // -1: no strips, the shown rectangle
    short strip[2][4] = {};
    unsigned short passes = 0; // map passes begun, counted (the host: whether a Present follows one)
};

inline MapCulling& MapCull()
{
    static MapCulling culling;
    return culling;
}

inline void BeginMapDraw()
{
    MapCull().drawing = true;
    ++MapCull().passes;
}

inline void EndMapDraw()
{
    MapCull().drawing = false;
}

// Whether a copy to (x, y), w x h, onto a surface of surface_width x surface_height is skipped.
inline bool CulledInMap(int surface_width, int surface_height, int x, int y, int w, int h)
{
    const MapCulling& c = MapCull();
    if (!c.drawing || !c.active || surface_width != 640 || surface_height != 480)
        return false;
    if (c.strips < 0)
        return x >= c.right || y >= c.bottom || x + w <= c.left || y + h <= c.top;
    for (int i = 0; i < c.strips; ++i) {
        const short* s = c.strip[i];
        if (x < s[2] && y < s[3] && x + w > s[0] && y + h > s[1])
            return false;
    }
    return true;
}

// Whether a map graphic anchored at (x, y) could reach the shown rectangle, or the band of kAdjacent round it (during
// the ground, the kept picture's rectangle): left, up, right and down say how far it may extend from the anchor, as
// its size is not known before it is loaded. The game's draw range reaches past the frame; a graphic that cannot
// show is not asked for (the TMainForm.cpp patch), so it is not loaded or kept. True outside the map pass.
constexpr int kAdjacent = 32;
inline bool MayShow(int x, int y, int left, int up, int right, int down)
{
    const MapCulling& c = MapCull();
    if (!c.drawing || !c.active)
        return true;
    return x - left < c.right + kAdjacent && x + right > c.left - kAdjacent && y - up < c.bottom + kAdjacent &&
           y + down > c.top - kAdjacent;
}

// A speech balloon w x h at (x, y) that the shown rectangle cuts (a character near its edge; the Sys_npc.cpp and
// Sys_player.cpp patches) moves in to show whole, as the colour build's wider view shows it. One wholly outside the
// shown rectangle stays where it is (unseen, as its speaker).
template <typename Coordinate>
inline void KeepInShown(Coordinate& x, Coordinate& y, int w, int h)
{
    const MapCulling& c = MapCull();
    if (!c.active || x >= c.right || y >= c.bottom || x + w <= c.left || y + h <= c.top)
        return;
    if (x + w > c.right)
        x = static_cast<Coordinate>(c.right - w);
    if (x < c.left)
        x = static_cast<Coordinate>(c.left);
    if (y + h > c.bottom)
        y = static_cast<Coordinate>(c.bottom - h);
    if (y < c.top)
        y = static_cast<Coordinate>(c.top);
}

// The ground pass. BeginGround: whether the game's ground and shadow loops must run this pass (all of the shown
// rectangle, or culled to the strips a scroll uncovered); false when the kept picture covers it all. origin_x and
// origin_y: where the map's tile 0,0 lands (scroll and shake included); the other values say what the ground looks
// like (the tile animation's frame counts only on a map whose ground animates).
bool BeginGround(verity::gfx::PixelBuffer& frame, int origin_x, int origin_y, int map_id, int tile_frame,
                 bool shadows);
// After the loops (run or not): puts the kept picture back and keeps the new one. animated: a ground tile animated
// in this pass's loops. Returns whether the ground animates (the game's has_animated_tiles, which its loops set).
bool EndGround(verity::gfx::PixelBuffer& frame, bool animated);
// A floor tile or shadow the loops wanted was not loaded yet: the next pass draws the ground whole again, over the
// kept picture, which stands in for what is still missing.
void GroundIncomplete();
// A map is loading: the kept picture is dropped.
void InvalidateGround();

} // namespace classic
