// The small-memory build's code segments (mac/segments.map; docs/DEVIATIONS.md, "Segments").
#pragma once

namespace verity::classic {

// Unloads every code segment but the runtime (1) and Main (2): each becomes purgeable, so the Memory Manager can
// take its memory back when it needs room, and the next call into it loads it again (without a disk read while it
// has not been purged). Safe only where no function of those segments is running: MacHost calls it from PollEvents,
// which only TApplication::Run calls (Forms.cpp), under WinMain (Endless.cpp), all in Main. Does nothing on
// PowerPC, which has no segments.
void UnloadPhaseSegments();

// Test builds (VERITY_TRACE): for each segment UnloadPhaseSegments may unload that is in memory, the longwords
// elsewhere in the application's memory (heap blocks in use, the stack, the globals) whose value is an address in
// it: what would lead into freed memory once it is purged. A "kept" trace line for each, up to a limit.
void TraceSegmentPointers();

} // namespace verity::classic
