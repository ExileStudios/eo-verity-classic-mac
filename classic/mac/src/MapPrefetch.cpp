// VerityPrefetchMapGraphics (client/adapt/MapPrefetch.h) for the classic Mac, in place of client/adapt/MapPrefetch.cpp.
//
// Verity's version gathers a map's bitmap ids and hands them to the asset store's prefetch, which only the browser
// has: natively PrefetchBitmaps, WaitForBitmaps and PrefetchMaps do nothing (platform/src/asset/Assets.cpp), so the
// native build gathers the ids and drops them. The Mac skips the gathering too: it walks all 250 x 250 cells of nine
// layers, seconds of work on a 68000 at every map change, for no effect.
#include "MapPrefetch.h"

void VerityPrefetchMapGraphics()
{
}
