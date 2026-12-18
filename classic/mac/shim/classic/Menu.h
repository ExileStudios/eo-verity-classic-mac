#pragma once

#include "LowResource.h"

#include <algorithm>

namespace classic {

constexpr int kMenuTicks = 8; // At most 96 ms of keyboard ticks after a slow menu pass.
bool InteractiveMenu();

struct MenuRows {
    int top = 480;
    int bottom = 0;

    void Include(int first, int end)
    {
        top = std::min(top, first);
        bottom = std::max(bottom, end);
    }

    bool Empty() const { return top >= bottom; }
};

// An empty band leaves ordinary presentation (including full repaints) alone.
inline MenuRows& ChangedMenuRows()
{
    static MenuRows rows;
    return rows;
}

struct MenuPaint {
    bool full = true;
    unsigned edits = ~0U;
    unsigned buttons = 0;
};

// The offscreen surface keeps the completed menu. Track only changes, never the contents of password fields.
class MenuCache {
public:
    MenuPaint Next(int page, unsigned buttons, unsigned caret, unsigned dirty, bool force)
    {
        MenuPaint result;
        if (page && page == page_ && !force)
            result = {false, dirty | (caret ^ caret_), buttons ^ buttons_};
        page_ = page;
        buttons_ = buttons;
        caret_ = caret;
        return result;
    }

private:
    int page_ = 0;
    unsigned buttons_ = 0;
    unsigned caret_ = 0;
};

MenuPaint PrepareMenu();

} // namespace classic
