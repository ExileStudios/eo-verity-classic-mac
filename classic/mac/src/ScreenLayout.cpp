// The layout of a screen smaller than the game's 640 x 480 frame (classic/ScreenLayout.h). The 512 x 342 screen of
// the compact Macs has its own pieces for the title, the character slots and the game; any other screen, or another
// of the game's screens, shows the frame's middle. Coordinates are the game's (frame) and the screen's.
#include <classic/ScreenLayout.h>

#include <algorithm>

namespace verity::classic {

namespace {

constexpr int kFrameWidth = 640;
constexpr int kFrameHeight = 480;

// The game on 512 x 342, top to bottom:
// - the map's view (frame rows 54 to 215, the player in the middle), the HUD's bars and the back button over its top;
// - a tool bar: the panel's six tabs and five buttons, then the chat bar's icons, in one row (the panel is too wide
//   for its two icon columns beside the text), a strip of the frame's border at each end;
// - the chat bar;
// - the panel's text box whole, scroll bar included (the game wraps its text to the box), the border at each side;
// - the status line.
constexpr ScreenPiece kGame[] = {
    {56, 54, 512, 162, 0, 0},     // the map's view
    {56, 0, 488, 16, 8, 0},       // the HUD's bars
    {590, 10, 32, 24, 480, 16},   // the back button
    {0, 340, 16, 20, 0, 162},     // the tool bar: the border
    {60, 330, 40, 20, 16, 162},   // the panel's tabs
    {60, 350, 40, 20, 56, 162},
    {60, 370, 40, 20, 96, 162},
    {60, 390, 40, 20, 136, 162},
    {60, 410, 40, 20, 176, 162},
    {60, 430, 40, 20, 216, 162},
    {588, 350, 40, 20, 256, 162}, // the panel's buttons
    {588, 370, 40, 20, 296, 162},
    {588, 390, 40, 20, 336, 162},
    {588, 410, 40, 20, 376, 162},
    {588, 430, 40, 20, 416, 162},
    {592, 309, 40, 20, 456, 162}, // the chat bar's icons
    {0, 340, 16, 20, 496, 162},   // the border
    {9, 309, 500, 19, 0, 182},    // the chat bar, framed: its left 500 (where the typing shows), its right end
    {579, 309, 12, 19, 500, 182},
    {0, 330, 8, 121, 0, 201},     // the panel: the border
    {100, 330, 488, 121, 8, 201}, // its text box and scroll bar
    {0, 330, 16, 121, 496, 201},  // the border
    {60, 451, 437, 20, 0, 322},   // the status line, framed: its left (the message) and its right (the clock)
    {556, 451, 75, 20, 437, 322},
};

// The title (main menu and log-in): the artwork's lower right, where its characters stand, whole to their feet; the
// logo at the top left; the menu's buttons and the log-in box.
constexpr ScreenPiece kTitle[] = {
    {80, 138, 512, 342, 0, 0},      // the artwork; the log-in box falls at its own place in it
    {16, 36, 272, 108, 0, 0},       // the logo
    {24, 280, 184, 164, 0, 142},    // the menu's buttons, over where the artwork would show their right half
    {264, 282, 328, 166, 184, 144}, // the log-in box
};

// The character slots down the right, the artwork's character at the left with the Create and Password buttons and
// the back button over it.
constexpr ScreenPiece kCharacterSelect[] = {
    {48, 138, 232, 342, 0, 0},
    {332, 41, 280, 114, 232, 0},
    {332, 165, 280, 114, 232, 114},
    {332, 289, 280, 114, 232, 228},
    {333, 418, 119, 38, 0, 264},  // Create, whole and alone (the two buttons sit side by side at 333 and 453)
    {453, 418, 119, 38, 0, 304},  // Password
    {588, 10, 40, 28, 184, 0},
};

template <int N>
int Copy(const ScreenPiece (&from)[N], ScreenPiece* to)
{
    std::copy(from, from + N, to);
    return N;
}

bool Inside(const ::classic::PopupRect& popup, const ScreenPiece& piece)
{
    return popup.x >= piece.src_x && popup.y >= piece.src_y && popup.x + popup.w <= piece.src_x + piece.width &&
           popup.y + popup.h <= piece.src_y + piece.height;
}

} // namespace

int BuildScreenLayout(ScreenPhase phase, const ::classic::PopupRect* popups, int popup_count, int width, int height,
                      ScreenPiece* pieces)
{
    int count = 0;
    // Where a window goes: where the frame's offset puts it (on the map's view, at its place there), moved in to fit.
    int offset_x = (kFrameWidth - width) / 2;
    int offset_y = (kFrameHeight - height) / 2;
    const bool compact = width == 512 && height == 342;
    if (compact && phase == ScreenPhase::kGame) {
        count = Copy(kGame, pieces);
        offset_x = kGame[0].src_x - kGame[0].dst_x;
        offset_y = kGame[0].src_y - kGame[0].dst_y;
    } else if (compact && phase == ScreenPhase::kTitle) {
        count = Copy(kTitle, pieces);
    } else if (compact && phase == ScreenPhase::kCharacterSelect) {
        count = Copy(kCharacterSelect, pieces);
    } else {
        pieces[count++] = {static_cast<short>(std::max(0, offset_x)), static_cast<short>(std::max(0, offset_y)),
                           static_cast<short>(std::min(width, kFrameWidth)),
                           static_cast<short>(std::min(height, kFrameHeight)), 0, 0};
    }
    const int base_count = count;
    // A window the game draws in several copies (a message box's halves) is one window: copies that touch or overlap
    // are joined into their bounding box first, so they move together and none lands apart over another control.
    ::classic::PopupRect windows[::classic::kMostPopups];
    int window_count = 0;
    for (int i = 0; i < popup_count && window_count < ::classic::kMostPopups; ++i)
        windows[window_count++] = popups[i];
    for (bool joined = true; joined;) {
        joined = false;
        for (int i = 0; i < window_count && !joined; ++i) {
            for (int j = i + 1; j < window_count && !joined; ++j) {
                ::classic::PopupRect& a = windows[i];
                const ::classic::PopupRect& b = windows[j];
                if (a.x > b.x + b.w + 2 || b.x > a.x + a.w + 2 || a.y > b.y + b.h + 2 || b.y > a.y + a.h + 2)
                    continue;
                const int left = std::min(a.x, b.x);
                const int top = std::min(a.y, b.y);
                const int right = std::max(a.x + a.w, b.x + b.w);
                const int bottom = std::max(a.y + a.h, b.y + b.h);
                a = {static_cast<short>(left), static_cast<short>(top), static_cast<short>(right - left),
                     static_cast<short>(bottom - top)};
                windows[j] = windows[--window_count];
                joined = true;
            }
        }
    }
    bool hidden[kMostPieces] = {};
    for (int i = 0; i < window_count && count < kMostPieces; ++i) {
        const ::classic::PopupRect& popup = windows[i];
        // In the game the panel's own drawing (under the map's view) is the panel's pieces, not a window.
        if (phase == ScreenPhase::kGame && compact && popup.y >= 309)
            continue;
        int covered_x = 0;
        int covered_y = 0;
        bool covered = false;
        bool shown = false;
        for (int j = base_count - 1; j >= 0; --j) {
            const ScreenPiece& piece = pieces[j];
            if (!Inside(popup, piece))
                continue;
            covered_x = popup.x - piece.src_x + piece.dst_x;
            covered_y = popup.y - piece.src_y + piece.dst_y;
            shown = true;
            for (int k = j + 1; k < base_count; ++k) {
                const ScreenPiece& above = pieces[k];
                if (covered_x < above.dst_x + above.width && above.dst_x < covered_x + popup.w &&
                    covered_y < above.dst_y + above.height && above.dst_y < covered_y + popup.h) {
                    shown = false;
                    break;
                }
            }
            covered = !shown;
            break;
        }
        if (shown)
            continue;
        if (covered) {
            // Restore the covered window at the same coordinates, including the leading partial byte.
            const int leading = covered_x & 7;
            pieces[count++] = {static_cast<short>(popup.x - leading), popup.y,
                               static_cast<short>(popup.w + leading), popup.h,
                               static_cast<short>(covered_x - leading), static_cast<short>(covered_y)};
            continue;
        }
        // Where a piece already shows the window's top left corner, the window goes there, over what that piece
        // shows of it (no second copy of its corner beside the whole window); otherwise the frame's offset.
        int place_x = offset_x;
        int place_y = offset_y;
        int placed_in = -1;
        for (int j = 0; j < base_count; ++j) {
            const ScreenPiece& piece = pieces[j];
            if (piece.width >= 128 && piece.height >= 100 && popup.x >= piece.src_x &&
                popup.x < piece.src_x + piece.width && popup.y >= piece.src_y && popup.y < piece.src_y + piece.height) {
                place_x = piece.src_x - piece.dst_x;
                place_y = piece.src_y - piece.dst_y;
                placed_in = j;
            }
        }
        // Another piece whose part of the frame the window covers (the character screen's buttons, moved apart from
        // the slots the window sits over) would show a slice of the window there: it keeps its last picture while the
        // window is up (ScreenPiece::kept, the host's). The first piece, the screen's base, is always drawn.
        for (int j = 1; j < base_count; ++j) {
            const ScreenPiece& piece = pieces[j];
            if (j != placed_in && popup.x < piece.src_x + piece.width && piece.src_x < popup.x + popup.w &&
                popup.y < piece.src_y + piece.height && piece.src_y < popup.y + popup.h)
                hidden[j] = true;
        }
        const int w = std::min<int>(popup.w, width);
        const int h = std::min<int>(popup.h, height);
        const int x = std::clamp(popup.x - place_x, 0, width - w) & ~7;
        const int y = std::clamp(popup.y - place_y, 0, height - h);
        pieces[count++] = {popup.x, popup.y, static_cast<short>(w), static_cast<short>(h), static_cast<short>(x),
                           static_cast<short>(y)};
    }
    for (int j = 1; j < base_count; ++j)
        pieces[j].kept = hidden[j] ? 1 : 0;
    return count;
}

} // namespace verity::classic
