// Whether the game's timer loads queued map graphics now (the TMainForm.cpp patch, Timer1Timer). The small-memory
// build holds them while its cushion is spent or the heap is nearly full (mac/src/MacHost.cpp): the next graphic
// would take the room a window or a sprite needs, and the host frees the least recently drawn ones first. What is
// still queued shows as it last was (the ground's kept picture) and loads once there is room. Other builds never
// hold them. classic/docs/DEVIATIONS.md, "Memory".
#pragma once

namespace classic {

bool MapLoadsHeld();

} // namespace classic
