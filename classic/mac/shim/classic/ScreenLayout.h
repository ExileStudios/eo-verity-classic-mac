// The layout of a screen smaller than the game's 640 x 480 frame (the SE's and the Plus's 512 x 342): the frame is
// shown at 1:1 in pieces, each a rectangle of the frame placed somewhere on the screen, so the whole interface fits
// (the HUD's bars, the map, the chat bar, the panel, the status line; the title's logo, buttons and log-in box; the
// character slots). The map's view is the part that shrinks. A window the game opens (a dialog, a chest, a message
// box) is a piece of its own, over the others. Mouse positions go back through the same pieces. classic/docs/
// DEVIATIONS.md, "Screen".
#pragma once

namespace classic {

// A window the game drew this frame: a plain (unkeyed) copy of 100 x 60 or more and narrower than the frame onto a
// frame-sized surface (the TDxDraw.cpp patch). The host takes them at each Present.
struct PopupRect {
    short x, y, w, h;
};

constexpr int kMostPopups = 8;

inline PopupRect* Popups()
{
    static PopupRect popups[kMostPopups];
    return popups;
}

inline int& PopupCount()
{
    static int count = 0;
    return count;
}

inline void NotePopup(int x, int y, int w, int h)
{
    if (w < 100 || h < 60 || w >= 600)
        return;
    PopupRect* popups = Popups();
    for (int i = 0; i < PopupCount(); ++i)
        if (popups[i].x == x && popups[i].y == y && popups[i].w == w && popups[i].h == h)
            return;
    if (PopupCount() < kMostPopups)
        popups[PopupCount()++] = {static_cast<short>(x), static_cast<short>(y), static_cast<short>(w),
                                  static_cast<short>(h)};
}

} // namespace classic

namespace verity::classic {

enum class ScreenPhase { kOther, kTitle, kCharacterSelect, kGame };

// The game's screen now (src/ScreenPhase.cpp, a game unit).
ScreenPhase ScreenPhaseNow();

// One piece: the frame's rectangle at (src_x, src_y), width x height, shown at (dst_x, dst_y) on the screen; dst_x is
// a multiple of 8 (whole bytes of the 1-bit screen). kept: a window covers its part of the frame, so the screen shows
// its last picture there (the host keeps one for each small piece off the game's screen).
struct ScreenPiece {
    short src_x, src_y, width, height, dst_x, dst_y;
    short kept = 0;
};

constexpr int kMostPieces = 32;

// The pieces for `phase` on a screen of `width` x `height`, the game's windows (`popups`) last; returns their count.
int BuildScreenLayout(ScreenPhase phase, const ::classic::PopupRect* popups, int popup_count, int width, int height,
                      ScreenPiece* pieces);

} // namespace verity::classic
