#pragma once

#include "LowResource.h"

#include <cstdint>

namespace classic {

enum class WorldPart {
    All,
    Surfaces,
    Menu,
    Background,
    Controls,
    Frames,
    Icons,
    Emotes,
    Effects,
    Panels,
    Paperdoll,
    Lists,
    Book,
    Social,
    Ready
};

struct WorldLoad {
    WorldPart next = WorldPart::Surfaces;
    int drawn = 0;
    std::uint32_t request_started = 0;

    bool DelayDone(std::uint32_t now) const { return now - request_started >= 24; }

    template <class Menu, class Request, class Load>
    bool Advance(Menu& menu, int stage, bool needs_file, Request request, Load load)
    {
        if (menu.IsEnteringGame()) {
            // A file can arrive while the interface loads. The final enter request needs the complete interface.
            if ((needs_file || next == WorldPart::Ready) && menu.IsRequestDelayDone())
                request();
            else if (drawn == stage && next != WorldPart::Ready && !(needs_file && menu.request_delay_ticks)) {
                load(next);
                next = static_cast<WorldPart>(static_cast<int>(next) + 1);
            }
        }
        if (drawn == stage)
            return false;
        drawn = stage;
        return true;
    }
};

bool ShowingWorldLoad();
bool AdvanceWorldLoad();

} // namespace classic
