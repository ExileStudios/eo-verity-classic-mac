// The small-memory build: when the heap runs low during play, the map's graphics are let go. Built as a game unit: it
// reads and calls the game's own objects. classic/docs/DEVIATIONS.md, "Memory".
#include <vcl.h>
#include "Tmainform.h"
#include "Animationprotector.h"
#include "Gfxprotection.h"
#include "Gfx_mapblends.h"
#include "Gfx_mapeffects.h"
#include "Gfx_mapitems.h"
#include "Gfx_mapmasks.h"
#include "Gfx_mapobjects.h"
#include "Gfx_maptiles.h"
#include "Gfx_maptops.h"
#include "Gfx_mapwalls.h"

namespace verity::classic {

namespace {

// Past every layer's purge age (16 to 120 age passes).
constexpr unsigned short kExpired = 200;

// The loaded graphics of `list` that no frame drew in the last `idle` age passes get past the purge age, so the
// layer's own PurgeUnusedGraphics frees them now rather than 16 or more passes later. Returns how many.
template <class List>
int Expire(List& list, int idle)
{
    int count = 0;
    for (typename List::iterator it = list.begin(); it != list.end(); it++) {
        if (it->is_loaded && it->idle_ticks >= idle && it->idle_ticks < kExpired) {
            it->idle_ticks = kExpired;
            ++count;
        }
    }
    return count;
}

bool InGame()
{
    return MainForm && MainForm->animation && MainForm->gfx && MainForm->animation->GetScreenMode() == ScreenMode_Game;
}

} // namespace

int PurgeIdleGraphics(int idle)
{
    if (!InGame() || idle < 1)
        return 0;
    GfxController* gfx = MainForm->gfx;
    const int count = Expire(gfx->objects->entries, idle) + Expire(gfx->masks->entries, idle) +
                      Expire(gfx->walls->entries, idle) + Expire(gfx->tiles->entries, idle) +
                      Expire(gfx->tops->entries, idle) + Expire(gfx->blends->entries, idle) +
                      Expire(gfx->items->items, idle) + Expire(gfx->items->sub_items, idle) +
                      Expire(gfx->effects->entries, idle);
    if (count) {
        gfx->objects->PurgeUnusedGraphics();
        gfx->masks->PurgeUnusedGraphics();
        gfx->walls->PurgeUnusedGraphics();
        gfx->tiles->PurgeUnusedGraphics();
        gfx->tops->PurgeUnusedGraphics();
        gfx->blends->PurgeUnusedGraphics();
        gfx->items->PurgeUnusedGraphics();
        gfx->effects->PurgeUnusedGraphics();
    }
    return count;
}

// Give the host a chance to service input and sockets between individual disk reads.
bool LoadOneGraphic(bool include_objects)
{
    if (!InGame())
        return false;
    GfxController* gfx = MainForm->gfx;
    if (gfx->tiles->pending_count)
        gfx->tiles->LoadPendingGraphic();
    else if (!include_objects)
        return false;
    else if (gfx->objects->pending_count)
        gfx->objects->LoadPendingGraphic();
    else if (gfx->walls->pending_count)
        gfx->walls->LoadPendingGraphic();
    else if (gfx->items->pending_count)
        gfx->items->LoadPendingGraphics();
    else if (gfx->masks->pending_count)
        gfx->masks->LoadPendingGraphic();
    else if (gfx->tops->pending_count)
        gfx->tops->LoadPendingGraphic();
    else if (gfx->blends->pending_count)
        gfx->blends->LoadPendingGraphic();
    else
        return false;
    return true;
}

// The last resort: the map's graphics, as the game lets them go at every change of map (Ctrl_interface.cpp's warp, the
// same calls in the same order), the ground's tiles only with `ground`. The map asks again for what it shows, and its
// queue loads it back over a few frames.
bool ReleaseMapGraphics(bool ground)
{
    if (!InGame())
        return false;
    GfxController* gfx = MainForm->gfx;
    gfx->objects->ReleaseGraphics();
    gfx->masks->ReleaseGraphics();
    gfx->walls->ReleaseGraphics();
    if (ground)
        gfx->tiles->ReleaseGraphics();
    gfx->tops->ReleaseGraphics();
    gfx->blends->ReleaseGraphics();
    gfx->items->ReleaseGraphics();
    return true;
}

} // namespace verity::classic
