// The surfaces the small-memory build makes with an ink plane only (verity/gfx/PixelBuffer.h, OpaqueOnly): the
// game's large panels that are only ever copied plainly (no colour key) to the screen's back buffer. A game patch
// names each before its Create; TDx_DrawSurface::Create (the TDxDraw.cpp patch) asks. classic/docs/DEVIATIONS.md,
// "Surfaces".
#pragma once

#include <algorithm>
#include <vector>

namespace classic {

inline std::vector<const void*>& OpaqueSurfaces()
{
    static std::vector<const void*> surfaces;
    return surfaces;
}

inline void MarkOpaqueOnly(const void* surface)
{
    if (std::find(OpaqueSurfaces().begin(), OpaqueSurfaces().end(), surface) == OpaqueSurfaces().end())
        OpaqueSurfaces().push_back(surface);
}

inline bool IsOpaqueOnly(const void* surface)
{
    return std::find(OpaqueSurfaces().begin(), OpaqueSurfaces().end(), surface) != OpaqueSurfaces().end();
}

// A frame-sized surface the game copies with a colour key (the menus' artwork: its characters over the backdrop):
// it keeps both planes, where a frame-sized surface otherwise keeps one.
inline std::vector<const void*>& KeyedSources()
{
    static std::vector<const void*> surfaces;
    return surfaces;
}

inline void MarkKeyedSource(const void* surface)
{
    if (std::find(KeyedSources().begin(), KeyedSources().end(), surface) == KeyedSources().end())
        KeyedSources().push_back(surface);
}

inline bool IsKeyedSource(const void* surface)
{
    return std::find(KeyedSources().begin(), KeyedSources().end(), surface) != KeyedSources().end();
}

// A surface object going away (TDx_DrawSurface's destructor, the TDxDraw.cpp patch) leaves both lists: the next object
// made at its address (a map tile or a sprite, after a dialog closed) is not taken for a one-plane panel. Kept, a tile
// made there came out as one opaque plane: white where it is see-through, until it was loaded again.
inline void ForgetSurface(const void* surface)
{
    // Each is in a list at most once (Mark... adds it only if absent).
    for (std::vector<const void*>* list : {&OpaqueSurfaces(), &KeyedSources()}) {
        const auto found = std::find(list->begin(), list->end(), surface);
        if (found != list->end())
            list->erase(found);
    }
}

} // namespace classic
