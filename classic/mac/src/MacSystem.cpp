// What this Mac offers, the start-up check against what the program needs, and the plain alert it stops with.
// MacSystem.h says why.
#include "MacSystem.h"

#include "MacHost.h"
#include "Settings.h"
#include <classic/LowResource.h>

#include <Dialogs.h>
#include <Fonts.h>
#include <Gestalt.h>
#include <LowMem.h>
#include <Memory.h>
#include <Menus.h>
#include <OSUtils.h>
#include <Processes.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <SegLoad.h>
#include <TextEdit.h>
#include <ToolUtils.h>
#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>

#if !defined(__powerpc__) && !defined(__ppc__)
// The code a stop runs, and what it reads, can't wait on a code segment: a heap too small for "Main" (1.25 MB) stops
// before main, in Retro68's segment loader. It goes in Retro68's Runtime segment (CODE 1, in memory from launch):
// .relocvars (the start-up code's own variables) is the one code section Elf2Mac's linker script puts there from
// every object, not by file. It calls only traps and the C library, which is in Runtime too.
#define VERITY_RUNTIME_SEGMENT __attribute__((section(".relocvars"), noinline))
#else
#define VERITY_RUNTIME_SEGMENT
#endif

#if !defined(VERITY_MONO_SURFACES)
namespace classic {
namespace {

bool DetectLowResource()
{
    if (const auto selected = verity::classic::LineSettings().low_resource)
        return *selected;
    const auto& system = verity::classic::System();
    if (!system.gestalt || system.system_version < 0x0700)
        return true;

    const auto read = [](OSType selector) -> unsigned long {
        LONGINT value = 0;
        return Gestalt(selector, &value) == noErr ? static_cast<unsigned long>(value) : 0;
    };
    const unsigned long hz = read('pclk'); // gestaltProcClkSpeed (Hz), absent from the Retro68 headers
    const unsigned long cpu = read(gestaltNativeCPUtype);
    const bool fallback =
        read(gestaltSysArchitecture) != gestaltPowerPC || cpu == gestaltCPU601 || cpu == gestaltCPU603;
    ProcessSerialNumber current{0, kCurrentProcess};
    ProcessInfoRec info{};
    info.processInfoLength = sizeof info;
    const auto partition = GetProcessInformation(&current, &info) == noErr ? info.processSize : 0;
    return NeedsLowResource(hz, read(gestaltPhysicalRAMSize), partition, fallback);
}

} // namespace

bool LowResource()
{
    static const bool enabled = DetectLowResource();
    return enabled;
}
} // namespace classic
#endif

namespace verity::classic {

namespace {

// The alert (rsrc/verity.r): an OK button and the text in four ParamText strings of up to 255 characters each.
constexpr short kStopAlert = 128;

void (*g_stop_cleanup)() = nullptr;

[[noreturn]] void StopWithText(const char* text);

// MemoryAdvice's text. The stops that run short of memory use it as it is: std::string's code is in a segment of its
// own (segments.map), which a heap with no room left may not be able to load.
VERITY_RUNTIME_SEGMENT const char* MemoryAdviceText()
{
    if (!System().multifinder)
        return "Keep the RAM cache small (Control Panel) and start fewer extensions (INITs).";
    if (System().system_version < 0x0700)
        return "Quit other applications, or give EO Verity more memory (select it in the Finder, choose Get Info and "
               "raise its memory size). On a 4 MB Mac with System 6, use the Finder, not MultiFinder (Special menu, "
               "Set Startup), and keep the RAM cache small (Control Panel).";
    return "Quit other applications, or give EO Verity more memory (select it in the Finder, choose Get Info and raise "
           "its memory size).";
}

#if !defined(__powerpc__) && !defined(__ppc__)
// What the partition holds beyond what MacSystem::partition_kb measures (the heap, the stack and the globals, from the
// heap's start up to A5): the jump table above A5, and some slack.
constexpr long kAboveA5Kb = 64;

// The SIZE resource's minimum partition (rsrc/verity.r, set by the build), KB; 0 where there is none.
VERITY_RUNTIME_SEGMENT long MinimumPartitionKb()
{
    Handle size = GetResource('SIZE', -1);
    if (size == nullptr || GetHandleSize(size) < 10)
        return 0;
    const auto* bytes = reinterpret_cast<const unsigned char*>(*size);
    const long minimum = (static_cast<long>(bytes[6]) << 24) | (static_cast<long>(bytes[7]) << 16) |
                         (static_cast<long>(bytes[8]) << 8) | static_cast<long>(bytes[9]);
    return minimum / 1024;
}

// The ROM's "unimplemented" routine, and the trap slots that held it and now hold the handlers below (at most the
// Toolbox table's 0x400 and the OS table's 0x100). A plain array: the guard goes in before the C++ constructors run
// and comes out after the destructors.
bool g_guarded = false;
ProcPtr g_unimplemented = nullptr;
std::uint16_t g_patched_traps[0x500];
std::size_t g_patched_count = 0;
ProcPtr g_debugger = nullptr; // the ROM's _Debugger routine, while the handler stands in for it (below)
// A little memory kept for the alert, which a heap with no room left for a code segment couldn't show otherwise.
Handle g_alert_reserve = nullptr;

VERITY_RUNTIME_SEGMENT void FreeAlertReserve()
{
    if (g_alert_reserve) {
        DisposeHandle(g_alert_reserve);
        g_alert_reserve = nullptr;
    }
}

// The Toolbox trap table's size: 0x200 entries on the 64K and 128K ROMs and the SE's, 0x400 from the Mac II on. On a
// small table a Toolbox trap past its end is the same slot as one 0x200 below it.
VERITY_RUNTIME_SEGMENT std::uint16_t ToolboxTrapCount()
{
    return GetToolTrapAddress(_InitGraf) == GetToolTrapAddress(static_cast<std::uint16_t>(_InitGraf + 0x200)) ? 0x200
                                                                                                             : 0x400;
}

// Whether a debugger (MacsBug) is installed: bit 5 of MacJmp's high byte (0x120) in 24-bit mode, of the byte at
// 0xBFF in 32-bit mode (Inside Macintosh: Memory, "Determining Whether a Debugger Is Installed").
VERITY_RUNTIME_SEGMENT bool DebuggerInstalled()
{
    const auto* flags = reinterpret_cast<const volatile std::uint8_t*>(LMGetMMU32Bit() == 1 ? 0x0BFF : 0x0120);
    return (*flags & 0x20) != 0;
}

VERITY_RUNTIME_SEGMENT const char* TrapName(std::uint16_t trap)
{
    switch (trap) {
    case 0xA1AD:
        return " (Gestalt, System 6.0.4 and later)";
    case 0xA88F:
        return " (OSDispatch, MultiFinder and System 7)";
    case 0xA9FF:
    case 0xABFF:
        return " (Debugger)";
    default:
        return "";
    }
}
#endif

} // namespace

#if !defined(__powerpc__) && !defined(__ppc__)
VERITY_RUNTIME_SEGMENT bool TrapAvailable(std::uint16_t trap)
{
    if (!g_unimplemented)
        g_unimplemented = GetToolTrapAddress(_Unimplemented);
    ProcPtr address;
    if (trap & 0x0800) {
        const auto index = static_cast<std::uint16_t>(trap & 0x07FF);
        if (index >= ToolboxTrapCount())
            return false;
        address = GetToolTrapAddress(static_cast<std::uint16_t>(0xA800 | index));
    } else {
        address = GetOSTrapAddress(static_cast<std::uint16_t>(0xA000 | (trap & 0x00FF)));
    }
    if (address == g_unimplemented)
        return false;
    const std::uint16_t mask = (trap & 0x0800) ? 0x0BFF : 0x08FF;
    for (std::size_t index = 0; index < g_patched_count; ++index) { // a missing trap the guard below answers for
        if ((g_patched_traps[index] & mask) == (trap & mask))
            return false;
    }
    return true;
}
#else
bool TrapAvailable(std::uint16_t)
{
    return true; // Mac OS 8 and 9: every call this program makes
}
#endif

VERITY_RUNTIME_SEGMENT const MacSystem& System()
{
    static MacSystem system;
    static bool read = false;
    if (read)
        return system;
    read = true;
#if defined(__powerpc__) || defined(__ppc__)
    system.gestalt = true;
    LONGINT response = 0;
    if (Gestalt(gestaltSystemVersion, &response) == noErr)
        system.system_version = static_cast<std::uint16_t>(response);
    if (Gestalt(gestaltQuickdrawVersion, &response) == noErr)
        system.quickdraw_version = response;
    system.open_data_fork = true;
    system.multifinder = true;
#else
    // SysEnvirons: System 4.1 and later, on every ROM this build runs on.
    if (TrapAvailable(_SysEnvirons)) {
        SysEnvRec environment{};
        SysEnvirons(curSysEnvVers, &environment);
        system.system_version = static_cast<std::uint16_t>(environment.systemVersion);
        system.machine_type = environment.machineType;
    }
    system.gestalt = TrapAvailable(_Gestalt);
    if (system.gestalt) {
        LONGINT response = 0;
        if (Gestalt(gestaltQuickdrawVersion, &response) == noErr)
            system.quickdraw_version = response;
    }
    system.open_data_fork = system.system_version >= 0x0700;
    system.multifinder = TrapAvailable(_OSDispatch);
#endif
    const long below_a5 = reinterpret_cast<long>(LMGetCurrentA5()) - reinterpret_cast<long>(ApplicationZone());
    system.partition_kb = below_a5 / 1024;
    return system;
}

std::string RequirementsUnmet()
{
    const MacSystem& system = System();
#if !defined(__powerpc__) && !defined(__ppc__)
    if (system.system_version < 0x0600) {
        char text[200];
        std::snprintf(text, sizeof text,
                      "EO Verity needs System 6.0 or later, on a Macintosh Plus, SE, Classic or any later Mac. "
                      "This Mac has System %X.%X.%X.",
                      system.system_version >> 8, (system.system_version >> 4) & 0xF, system.system_version & 0xF);
        return text;
    }
    // System 6's Finder without MultiFinder gives an application all the memory there is, whatever SIZE asks: less
    // than the minimum stops here, with what to do about it, before anything runs short. (MultiFinder, System 7 and
    // Mac OS 8 and 9 hold an application to its SIZE themselves.)
    const long minimum_kb = MinimumPartitionKb();
    if (system.partition_kb + kAboveA5Kb < minimum_kb) {
        char text[600];
        std::snprintf(text, sizeof text, "EO Verity needs %ld KB of memory and has %ld KB. %s", minimum_kb,
                      system.partition_kb + kAboveA5Kb, MemoryAdviceText());
        return text;
    }
#else
    (void)system;
#endif
    return {};
}

std::string MemoryAdvice()
{
    return MemoryAdviceText();
}

void SetStopCleanup(void (*cleanup)())
{
    g_stop_cleanup = cleanup;
}

void StopWithAlert(const std::string& text)
{
    StopWithText(text.c_str());
}

namespace {

[[noreturn]] VERITY_RUNTIME_SEGMENT void StopWithText(const char* text)
{
#if !defined(__powerpc__) && !defined(__ppc__)
    RestoreTraps();
    FreeAlertReserve();
#endif
    // A stop before main (a heap with no room for the program's code, or for a C++ constructor's memory) comes before
    // InitToolbox (MacHost.cpp), which is in a segment of its own: the same calls, here.
    const bool in_main = qd.thePort != nullptr;
    if (!in_main) {
        InitGraf(&qd.thePort);
        InitFonts();
        InitWindows();
        InitMenus();
        TEInit();
        InitDialogs(nullptr);
    }
#if defined(VERITY_TRACE)
    if (in_main)
        Trace(std::string("stop: ") + text);
#endif
    if (g_stop_cleanup) {
        void (*cleanup)() = g_stop_cleanup;
        g_stop_cleanup = nullptr;
        cleanup();
    }
    const std::size_t size = std::strlen(text);
    Str255 parts[4];
    for (int part = 0; part < 4; ++part) {
        const std::size_t from = static_cast<std::size_t>(part) * 255;
        const std::size_t length = from < size ? std::min<std::size_t>(255, size - from) : 0;
        parts[part][0] = static_cast<unsigned char>(length);
        if (length > 0)
            std::memcpy(parts[part] + 1, text + from, length);
    }
    ParamText(parts[0], parts[1], parts[2], parts[3]);
    InitCursor();
    if (GetResource('ALRT', kStopAlert) != nullptr)
        StopAlert(kStopAlert, nullptr);
    else
        SysBeep(30);
    ExitToShell();
    for (;;) {
    }
}

} // namespace

#if !defined(__powerpc__) && !defined(__ppc__)
extern "C" {
void UnimplementedOsTrap(); // the asm below
std::uint16_t g_os_trap = 0;
}

namespace {

// The alert's text for a missing trap; 0: its word was not where it should be (`caller`: where it came from).
VERITY_RUNTIME_SEGMENT const char* MissingTrapText(std::uint16_t trap, const void* caller)
{
    static char text[700];
    if (trap == _Debugger || trap == _DebugStr) {
        // Retro68's run time stops this way when its segment loader finds no room for a code segment.
        std::snprintf(text, sizeof text,
                      "EO Verity ran out of memory: there was no room to load part of its program (%ld KB of memory; "
                      "it needs %ld KB). %s",
                      System().partition_kb + kAboveA5Kb, MinimumPartitionKb(), MemoryAdviceText());
    } else if (trap != 0) {
        std::snprintf(text, sizeof text,
                      "EO Verity called trap %04X%s, which this Mac's ROM and System don't have, and has to stop. "
                      "Please report this, with your Mac's model and System version.",
                      trap, TrapName(trap));
    } else {
        std::snprintf(text, sizeof text,
                      "EO Verity called a trap this Mac's ROM and System don't have (from %08lX), and has to stop. "
                      "Please report this, with your Mac's model and System version.",
                      reinterpret_cast<unsigned long>(caller));
    }
    return text;
}

// A Toolbox trap: the Toolbox dispatcher jumps here with the caller's return address on the stack, just after the
// trap word.
[[noreturn]] VERITY_RUNTIME_SEGMENT void UnimplementedToolboxTrap()
{
    FreeAlertReserve();
    const auto* after = static_cast<const std::uint16_t*>(__builtin_return_address(0));
    const std::uint16_t word = after[-1];
    StopWithText(MissingTrapText((word & 0xF800) == 0xA800 ? word : 0, after));
}

} // namespace

// An OS trap: the OS dispatcher calls here with the trap word in D1, which UnimplementedOsTrap keeps.
extern "C" [[noreturn]] VERITY_RUNTIME_SEGMENT void UnimplementedOsTrapReport()
{
    FreeAlertReserve();
    StopWithText(MissingTrapText(static_cast<std::uint16_t>(0xA000 | (g_os_trap & 0x0FFF)), nullptr));
}

asm(R"(
    .section .relocvars,"ax"
    .globl UnimplementedOsTrap
UnimplementedOsTrap:
    move.w %d1,g_os_trap
    jmp UnimplementedOsTrapReport
    .text
)");

namespace {

// An exception before main sets its own handler (MacEntry.cpp): a C++ constructor that found no memory.
[[noreturn]] VERITY_RUNTIME_SEGMENT void TerminateBeforeMain()
{
    FreeAlertReserve();
    static char text[600];
    std::snprintf(text, sizeof text, "EO Verity ran out of memory as it started (%ld KB of memory). %s",
                  System().partition_kb + kAboveA5Kb, MemoryAdviceText());
    StopWithText(text);
}

VERITY_RUNTIME_SEGMENT void PatchUnimplementedTraps()
{
    if (g_guarded)
        return;
    g_guarded = true;
    const ProcPtr unimplemented = GetToolTrapAddress(_Unimplemented);
    g_unimplemented = unimplemented;
    const auto handler = reinterpret_cast<ProcPtr>(&UnimplementedToolboxTrap);
    const auto os_handler = reinterpret_cast<ProcPtr>(&UnimplementedOsTrap);
    const std::uint16_t toolbox_traps = ToolboxTrapCount();
    for (std::uint16_t index = 0; index < toolbox_traps; ++index) {
        const auto trap = static_cast<std::uint16_t>(0xA800 + index);
        if (trap != _Unimplemented && GetToolTrapAddress(trap) == unimplemented) {
            g_patched_traps[g_patched_count++] = trap;
            SetToolTrapAddress(handler, trap);
        }
    }
    for (std::uint16_t index = 0; index < 0x100; ++index) {
        const auto trap = static_cast<std::uint16_t>(0xA000 + index);
        if (GetOSTrapAddress(trap) == unimplemented) {
            g_patched_traps[g_patched_count++] = trap;
            SetOSTrapAddress(os_handler, trap);
        }
    }
    // _Debugger and _DebugStr (one slot) with no debugger installed: the routine there is not the unimplemented one,
    // yet stops the Mac with the same system error (ID 12). A debugger (MacsBug) keeps the slot.
    const ProcPtr debugger = GetToolTrapAddress(_Debugger);
    if (debugger != unimplemented && !DebuggerInstalled()) {
        g_debugger = debugger;
        SetToolTrapAddress(handler, _Debugger);
    }
    g_alert_reserve = NewHandle(8 * 1024);
    std::atexit(RestoreTraps);
}

} // namespace

// Retro68's start-up calls each entry of the .init section (a JMP to a function) before the C++ constructors, which
// load the code segments that hold them, the 1.25 MB "Main" first: a heap with no room for one stops in Retro68's
// segment loader, at DebugStr, and the guard has to be in place by then. An exception a constructor lets out (no
// memory) gets the same alert.
extern "C" VERITY_RUNTIME_SEGMENT void GuardBeforeConstructors()
{
    PatchUnimplementedTraps();
    std::set_terminate(TerminateBeforeMain);
}

asm(R"(
    .section .init,"ax"
    jmp GuardBeforeConstructors
    .text
)");

void GuardUnimplementedTraps()
{
    PatchUnimplementedTraps(); // done before the constructors (above); here should that entry not have run
#if defined(VERITY_TRACE)
    const MacSystem& system = System();
    char line[200];
    std::snprintf(line, sizeof line,
                  "system: %X.%X.%X, machine %d, QuickDraw %lX%s%s, %ld KB up to A5; %u traps guarded",
                  system.system_version >> 8, (system.system_version >> 4) & 0xF, system.system_version & 0xF,
                  system.machine_type, static_cast<unsigned long>(system.quickdraw_version),
                  system.gestalt ? ", Gestalt" : ", no Gestalt", system.multifinder ? ", MultiFinder" : "",
                  system.partition_kb, static_cast<unsigned>(g_patched_count));
    Trace(line);
#endif
}

VERITY_RUNTIME_SEGMENT void RestoreTraps()
{
    for (std::size_t index = 0; index < g_patched_count; ++index) {
        const std::uint16_t trap = g_patched_traps[index];
        if (trap & 0x0800)
            SetToolTrapAddress(g_unimplemented, trap);
        else
            SetOSTrapAddress(g_unimplemented, trap);
    }
    g_patched_count = 0;
    if (g_debugger) {
        SetToolTrapAddress(g_debugger, _Debugger);
        g_debugger = nullptr;
    }
}
#else
void GuardUnimplementedTraps()
{
}

void RestoreTraps()
{
}
#endif

} // namespace verity::classic
