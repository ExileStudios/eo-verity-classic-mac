// The classic Mac program's entry, in place of platform/src/legacy/Entry.cpp (which starts the SDL host): sets up the
// Toolbox host, makes the data folder beside the application the default directory, loads the fonts the asset step
// made, and calls the game's WinMain, as Entry.cpp does.
#include <vcl.h>

#include "MacFiles.h"
#include "MacHost.h"
#include "MacSystem.h"
#include "Settings.h"

#include <Gestalt.h>
#include <LowMem.h>
#include <Memory.h>
#include <OSUtils.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <Sound.h>

#include <classic/GameClock.h>
#include <classic/LowResource.h>
#include <compat/Paths.h>
#include <compat/SysUtils.h>

#include <verity/text/FontLibrary.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <new>
#include <string>
#include <utility>
#include <vector>

#if defined(VERITY_TRACE) && !defined(__powerpc__) && !defined(__ppc__)
extern "C" void SysErrorCaught(); // the asm below
#endif
#if defined(VERITY_POOLED_MALLOC)
extern "C" void VerityReserveTake(long bytes); // src/MacMalloc.c
#endif

namespace classic {
GameClock game_clock;
}

namespace {

// Retro68's gettimeofday advances about 10 ms per 60 Hz tick, then jumps at each whole second.
void LocalClock(int& year, int& month, int& day, int& hour, int& minute, int& second, int& millisecond)
{
    const auto time = classic::game_clock.Read(verity::host::Current());
    DateTimeRec date;
    SecondsToDate(time.seconds, &date);
    year = date.year;
    month = date.month;
    day = date.day;
    hour = date.hour;
    minute = date.minute;
    second = date.second;
    millisecond = time.milliseconds;
}

// The faces the asset step took from GDI (SEMANTICS.md #18), inside the data folder.
constexpr const char* kFontFolder = "verity/fonts";

// The free memory in the application heap, for the trace.
std::string FreeMemory()
{
    return std::to_string(FreeMem() / 1024) + " KB free, largest " + std::to_string(MaxBlock() / 1024) + " KB";
}

#if defined(VERITY_TRACE) && !defined(__powerpc__) && !defined(__ppc__)
void RestoreSystemError();
#endif

// What escaped the game: shown in a plain alert (a classic Mac has no console to print it to), then the program
// ends. Test runs end as Verity's does (abort), the last lines left on the screen.
[[noreturn]] void Terminate()
{
    std::string what = "an unknown exception";
    bool memory = false;
    if (const std::exception_ptr current = std::current_exception()) {
        try {
            std::rethrow_exception(current);
        } catch (const std::bad_alloc&) {
            what = "out of memory (" + FreeMemory() + ")";
            memory = true;
        } catch (const std::exception& error) {
            what = error.what();
        } catch (...) {
        }
    }
    verity::classic::Trace("verity: stopped: " + what);
#if defined(VERITY_TRACE)
    (void)memory;
    SysBeep(30);
    // Test runs: the last lines stay on the screen a while for the run's screenshots (the launcher that stands in for
    // the Finder starts the app again at once).
    LONGINT until;
    Delay(20 * 60, &until);
    verity::classic::RestoreTraps(); // abort runs no atexit functions
#if !defined(__powerpc__) && !defined(__ppc__)
    RestoreSystemError();
#endif
    std::abort();
#else
    verity::classic::StopWithAlert("EO Verity stopped: " + what + "." +
                                   (memory ? " " + verity::classic::MemoryAdvice() : std::string()));
#endif
}

} // namespace

#if defined(VERITY_TRACE)
namespace {
#if !defined(__powerpc__) && !defined(__ppc__)
struct StartupHeap {
    long bytes;
    long headroom;
    long free;
};

StartupHeap ReadStartupHeap()
{
    const THz zone = LMGetApplZone();
    const auto end = reinterpret_cast<std::intptr_t>(zone->bkLim);
    return {end - reinterpret_cast<std::intptr_t>(zone), reinterpret_cast<std::intptr_t>(LMGetApplLimit()) - end,
            zone->zcbFree};
}

void TraceStartupHeap(const char* stage, const StartupHeap& heap)
{
    char text[120];
    std::snprintf(text, sizeof text, "heap %s: %ld bytes, %ld free, %ld below application limit", stage, heap.bytes,
                  heap.free, heap.headroom);
    verity::classic::Trace(text);
}
#endif

// Test runs: the heap's state when a request fails, before std::bad_alloc unwinds anything. A heap with nothing
// left has no room for the trace's own strings either: a reserve made at start-up is let go first, after the heap
// is measured.
Ptr g_reserve = nullptr;
std::size_t g_last_request = 0; // the size the last operator new asked for (below)

void OutOfMemory()
{
    // Once: with the reserve gone the request fails as it would in play. The handler stays installed, so the
    // small-memory build's cushion (MacHost.cpp), which calls this one after its own, stays in place.
    if (!g_reserve)
        throw std::bad_alloc();
    const std::size_t asked = g_last_request;
    const long free_kb = FreeMem() / 1024;
    const long largest_kb = MaxBlock() / 1024;
    DisposePtr(g_reserve);
    g_reserve = nullptr;
    verity::classic::Trace("new failed: " + std::to_string(asked) + " bytes asked, " + std::to_string(free_kb) +
                           " KB free, largest " + std::to_string(largest_kb) + " KB");
}

#if !defined(__powerpc__) && !defined(__ppc__)
// Test runs on the 68k: a system error (the ROM calls SysError itself for its own) shows its number, the stack and
// the loaded segments on the screen in place of the bomb box: SysErrorCaught below. A trap the Mac lacks is every
// build's (MacSystem.cpp, GuardUnimplementedTraps).
ProcPtr g_system_error = nullptr;

void RestoreSystemError()
{
    if (g_system_error) {
        SetToolTrapAddress(g_system_error, _SysError);
        g_system_error = nullptr;
    }
}

void CatchSystemErrors()
{
    g_system_error = GetToolTrapAddress(_SysError);
    SetToolTrapAddress(reinterpret_cast<ProcPtr>(&SysErrorCaught), _SysError);
    std::atexit(RestoreSystemError);
}
#endif
} // namespace
#endif

#if !defined(VERITY_MONO_SURFACES)
namespace {
// A GDevice flag (bit 0, gdDevType): a colour device, not a monochrome one.
constexpr short kColourDevice = 1 << 0;

// The main screen's depth before ScreenTo256Colours changed it (0: unchanged), restored when the program ends.
short g_screen_depth = 0;

void RestoreScreenDepth()
{
    if (g_screen_depth != 0) {
        SetDepth(GetMainDevice(), g_screen_depth, kColourDevice, kColourDevice);
        g_screen_depth = 0;
    }
}

// The game draws in 256 colours or more. A colour Mac whose main screen is set lower (a Mac II family machine
// starts in black and white until the Monitors control panel says otherwise) is switched to 256 colours while the
// game runs, as the classic Mac's games did, and back when it ends.
void ScreenTo256Colours()
{
    if (verity::classic::System().quickdraw_version < gestalt32BitQD)
        return; // HasDepth and SetDepth come with 32-Bit QuickDraw (and Gestalt, which says so, with System 6.0.4)
    GDHandle screen = GetMainDevice();
    const short depth = (**(**screen).gdPMap).pixelSize;
    if (depth >= 8 || HasDepth(screen, 8, kColourDevice, kColourDevice) == 0)
        return;
    if (SetDepth(screen, 8, kColourDevice, kColourDevice) == noErr) {
        g_screen_depth = depth;
        std::atexit(RestoreScreenDepth);
        verity::classic::Trace("screen: " + std::to_string(depth) + "-bit to 8-bit");
    }
}
} // namespace
#endif

#if defined(VERITY_TRACE)
#if !defined(__powerpc__) && !defined(__ppc__)
// Test runs on the 68k: a system error shows its number, the stack and where each loaded code segment sits, in
// place of the bomb box, so a run's screenshot says where it happened (the segment's offset, against the linked
// ELF beside the app). SysErrorCaught keeps the stack pointer and D0 (the error) before any C++ code runs.
extern "C" {
std::uint32_t g_syserror_sp = 0;
std::int16_t g_syserror_code = 0;

[[noreturn]] void SysErrorReport()
{
    const auto* stack = reinterpret_cast<const std::uint32_t*>(g_syserror_sp);
    char text[160];
    std::snprintf(text, sizeof text, "system error %d, stack %08lX:", g_syserror_code,
                  static_cast<unsigned long>(g_syserror_sp));
    verity::classic::Trace(text);
    for (int row = 0; row < 3; ++row) {
        std::snprintf(text, sizeof text, "%08lX %08lX %08lX %08lX %08lX %08lX %08lX %08lX",
                      static_cast<unsigned long>(stack[row * 8]), static_cast<unsigned long>(stack[row * 8 + 1]),
                      static_cast<unsigned long>(stack[row * 8 + 2]), static_cast<unsigned long>(stack[row * 8 + 3]),
                      static_cast<unsigned long>(stack[row * 8 + 4]), static_cast<unsigned long>(stack[row * 8 + 5]),
                      static_cast<unsigned long>(stack[row * 8 + 6]), static_cast<unsigned long>(stack[row * 8 + 7]));
        verity::classic::Trace(text);
    }
    std::string segments = "code at:";
    SetResLoad(false);
    const short count = Count1Resources('CODE');
    for (short index = 1; index <= count; ++index) {
        Handle segment = Get1IndResource('CODE', index);
        if (segment == nullptr || *segment == nullptr)
            continue;
        short id;
        ResType type;
        Str255 name;
        GetResInfo(segment, &id, &type, name);
        std::snprintf(text, sizeof text, " %d=%08lX", id, reinterpret_cast<unsigned long>(StripAddress(*segment)));
        segments += text;
    }
    SetResLoad(true);
    verity::classic::Trace(segments);
    for (;;) {
        LONGINT until;
        Delay(600, &until);
    }
}
}

asm(R"(
    .text
    .globl SysErrorCaught
SysErrorCaught:
    move.l %sp,g_syserror_sp
    move.w %d0,g_syserror_code
    jsr SysErrorReport
)");
#endif

#if !defined(__powerpc__) && !defined(__ppc__)
// Test runs on the 68k: every calloc's size kept for OutOfMemory (the linker's --wrap=calloc, CMakeLists.txt). The
// program's operator new (platform/src/legacy/Heap.cpp) takes its zero-filled blocks from calloc.
extern "C" void* __real_calloc(std::size_t count, std::size_t size);
extern "C" void* __wrap_calloc(std::size_t count, std::size_t size)
{
    g_last_request = count * size;
#if defined(VERITY_TRACE_NEW)
    void* block = __real_calloc(count, size);
    if (block != nullptr && count * size >= 16 * 1024)
        verity::classic::NoteLarge(block, count * size); // the heap census's large blocks (TraceNew.cpp)
    return block;
#else
    return __real_calloc(count, size);
#endif
}
#endif
#endif

int main(int, char**)
{
#if defined(VERITY_TRACE) && !defined(__powerpc__) && !defined(__ppc__)
    const StartupHeap initial_heap = ReadStartupHeap();
#endif
#if !defined(__powerpc__) && !defined(__ppc__)
    // A 68000 Mac gives an application 8 KB of stack; C++ exception unwinding alone takes several KB. 32 KB, taken
    // from the heap's end before it grows (on the SE, start-up stopped with "stack collision with heap" with 8).
    SetApplLimit(LMGetApplLimit() - 24 * 1024);
#endif
    // The whole partition for the heap, and master pointers for the handles the Toolbox makes.
    MaxApplZone();
#if defined(VERITY_TRACE) && !defined(__powerpc__) && !defined(__ppc__)
    const StartupHeap expanded_heap = ReadStartupHeap();
#endif
    for (int i = 0; i < 16; ++i)
        MoreMasters();
#if defined(VERITY_POOLED_MALLOC)
    // 64 KB low in the heap, kept until the game's own graphics are made (src/MacMalloc.c).
    VerityReserveTake(64 * 1024);
#endif
    verity::classic::InitToolbox();
    std::set_terminate(Terminate);
#if defined(VERITY_TRACE)
    g_reserve = NewPtr(8 * 1024); // room for the trace's own lines; more would make test runs tighter than play
    std::set_new_handler(OutOfMemory);
#endif
    verity::classic::Trace("verity: start, " + FreeMemory());
    // What this Mac has, read once; every trap it lacks answers with a plain alert instead of a bomb; and a Mac that
    // can't run the program says why (MacSystem.h).
    verity::classic::GuardUnimplementedTraps();
#if defined(VERITY_TRACE) && !defined(__powerpc__) && !defined(__ppc__)
    TraceStartupHeap("on entry", initial_heap);
    TraceStartupHeap("after MaxApplZone", expanded_heap);
    CatchSystemErrors();
#endif
    if (const std::string unmet = verity::classic::RequirementsUnmet(); !unmet.empty())
        verity::classic::StopWithAlert(unmet);

#if !defined(VERITY_MONO_SURFACES)
    ScreenTo256Colours();
#endif
    const verity::classic::Settings& settings = verity::classic::LineSettings();
    verity::classic::MacHost::Options options;
    options.exit_after_ms = settings.exit_after_ms;
    verity::classic::MacHost host(options);
    if (!host.ok())
        verity::classic::StopWithAlert("EO Verity could not open its window (" + host.error() + ").");
    verity::host::SetCurrent(&host);
    classic::game_clock.start_seconds = LMGetTime();
    verity::classic::Trace("verity: window, " + FreeMemory());
    if (::classic::LowResource()) {
        verity::classic::Trace("verity: low resource mode");
        if (!settings.exit_after_ms)
            host.ShowMessage("Low Resource Mode",
                             "EO Verity will use a highly optimized network and rendering loop on this Mac. "
                             "Some visual effects are reduced.");
    }

    if (!verity::classic::EnterDataFolder(settings.data_folder)) {
        host.ShowMessage("Endless Online", "The game data folder \"" + settings.data_folder +
                                               "\" was not found beside the application.\r\rclassic/README.md says "
                                               "how to make it from your own copy of the game.");
        verity::host::SetCurrent(nullptr);
        return 1;
    }

    const std::vector<std::string> font_files = verity::classic::FilesInFolder(kFontFolder);
    verity::classic::Trace("verity: data folder, " + std::to_string(font_files.size()) + " font files");
    int fonts = 0;
    for (const std::string& file : font_files)
        if (file.size() > 7 && file.compare(file.size() - 7, 7, ".eofont") == 0 &&
            verity::text::FontLibrary::Instance().LoadFile(compat::ResolvePath(file)))
            ++fonts;
    verity::classic::Trace("verity: " + std::to_string(fonts) + " fonts, " + FreeMemory());

    char command_line[] = "";
    Sysutils::SetLocalClock(LocalClock);
    const int result = WinMain(nullptr, nullptr, command_line, SW_SHOWNORMAL);
    Sysutils::SetLocalClock(nullptr);
    verity::classic::Trace("verity: exit " + std::to_string(result) + " after " +
                           std::to_string(host.frames_presented()) + " frames");
#if defined(VERITY_TRACE)
    LONGINT until;
    Delay(20 * 60, &until); // the last lines on the screen a while, as in Terminate
#endif
    verity::host::SetCurrent(nullptr);
    return result;
}
