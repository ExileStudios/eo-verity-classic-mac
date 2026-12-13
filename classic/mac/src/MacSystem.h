// What this Mac's ROM and System offer, checked once at start-up, and the plain alert the program stops with when
// the Mac can't run it.
//
// A trap the ROM and System don't have is never called: on a Macintosh SE with System 6.0.3, Gestalt (A1AD, new in
// 6.0.4) stops the Mac with "unimplemented trap". Every call newer than the 128K ROM and System 6.0 goes through a
// check here first and has a System 6 way round it.
#pragma once

#include <cstdint>
#include <string>

namespace verity::classic {

struct MacSystem {
    std::uint16_t system_version = 0; // 0x0608 for System 6.0.8 (SysEnvirons)
    short machine_type = 0;           // SysEnvirons' envMacPlus, envSE, ...
    bool gestalt = false;             // the Gestalt trap (System 6.0.4 and later)
    long quickdraw_version = 0;       // gestaltQuickdrawVersion; 0 (the original QuickDraw) without Gestalt
    bool open_data_fork = false;      // PBHOpenDF: System 7 and later
    bool multifinder = false;         // _OSDispatch (MultiFinder, or System 7)
    long partition_kb = 0;            // the heap, stack and globals: the partition up to A5, KB
};

// Read once, at the first call (no Toolbox needed: a stop before main reads it too).
const MacSystem& System();

// Whether `trap` (an A-line trap word, OS or Toolbox) has an implementation on this Mac, not the ROM's
// "unimplemented" routine (Inside Macintosh: Operating System Utilities, "TrapAvailable").
bool TrapAvailable(std::uint16_t trap);

// Why this Mac can't run the program (empty when it can): a ROM or System too old, or a partition too small.
std::string RequirementsUnmet();

// What a player can do about too little memory, for an alert: under MultiFinder (or System 7 and later) and without.
std::string MemoryAdvice();

// A plain alert with `text` and an OK button (the Dialog Manager's, from the application's ALRT 128), for a stop the
// player must see: no bomb, no silent beep. Works before the game's window exists and with the heap nearly full.
[[noreturn]] void StopWithAlert(const std::string& text);

// Every trap this Mac lacks pointed at a handler that shows a plain alert naming it, then quits, in place of the
// System's "unimplemented trap" bomb; put back by RestoreTraps (at exit, and before any stop). Retro68's run-time
// asserts call DebugStr, which without MacsBug stops the Mac the same way, and is taken over too: its segment loader
// does so when the heap has no room for a code segment, and the alert says so. The guard goes in before the C++ constructors (the .init entry in
// MacSystem.cpp), which load code segments of their own; the call from main traces what the Mac has (test runs).
void GuardUnimplementedTraps();
void RestoreTraps();

// What to do before the program stops early (the menu bar given back on the compact Macs): set by MacHost.
void SetStopCleanup(void (*cleanup)());

} // namespace verity::classic
