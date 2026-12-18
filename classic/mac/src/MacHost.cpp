#include "MacHost.h"
#include "MacTcp.h"
#include "MacSystem.h"
#include "Segments.h"

#if defined(VERITY_MAC_AUDIO)
#include "audio/MacAudio.h"
#endif

#include <Events.h>
#include <Files.h>
#include <Fonts.h>
#include <LowMem.h>
#include <Memory.h>
#include <Menus.h>
#include <OSUtils.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <TextEdit.h>
#include <Timer.h>
#include <ToolUtils.h>
#include <Windows.h>

#include <algorithm>
#include <cstring>
#include <new>
#include <vector>

#include <classic/FileProgress.h>
#include <classic/MapCull.h>
#include <classic/MapLoads.h>
#if defined(VERITY_MONO_SURFACES)
#include <classic/Menu.h>
#endif
#include <classic/RenderBudget.h>
#include <classic/ScreenLayout.h>
#include <classic/WorldLoad.h>
#if defined(VERITY_TRACE)
#include <cctype>
#include <cstdio>

#include "ScriptGame.h"

namespace verity::gfx {
std::string TakeSlowCopies(); // Blit.cpp: the copies that went pixel by pixel since the last call
}
#endif

namespace verity::classic {

namespace {

#if defined(VERITY_MONO_SURFACES)
// The small-memory build's cushion (PollEvents): let go to the first request the heap cannot meet.
Ptr g_cushion = nullptr;
std::new_handler g_next_new_handler = nullptr;

void LetCushionGo()
{
    if (g_cushion) {
        DisposePtr(g_cushion);
        g_cushion = nullptr;
        return; // operator new asks again
    }
    if (g_next_new_handler) {
        g_next_new_handler();
        return;
    }
    throw std::bad_alloc();
}
#endif

// The Windows virtual-key (VK_*) and DirectInput (DIK_*) codes of each Macintosh key code (an ADB keyboard's, the
// SE's and every later Mac's). 0: a key the original's keyboard did not have.
struct KeyCodes {
    std::uint8_t virtual_key;
    std::uint8_t scan_code;
};

constexpr KeyCodes kNoKey{0, 0};

KeyCodes KeyFromMac(int code)
{
    static const KeyCodes kKeys[128] = {
        {0x41, 0x1E}, {0x53, 0x1F}, {0x44, 0x20}, {0x46, 0x21}, // 0  A S D F
        {0x48, 0x23}, {0x47, 0x22}, {0x5A, 0x2C}, {0x58, 0x2D}, // 4  H G Z X
        {0x43, 0x2E}, {0x56, 0x2F}, kNoKey,       {0x42, 0x30}, // 8  C V (ISO) B
        {0x51, 0x10}, {0x57, 0x11}, {0x45, 0x12}, {0x52, 0x13}, // 12 Q W E R
        {0x59, 0x15}, {0x54, 0x14}, {0x31, 0x02}, {0x32, 0x03}, // 16 Y T 1 2
        {0x33, 0x04}, {0x34, 0x05}, {0x36, 0x07}, {0x35, 0x06}, // 20 3 4 6 5
        {0xBB, 0x0D}, {0x39, 0x0A}, {0x37, 0x08}, {0xBD, 0x0C}, // 24 = 9 7 -
        {0x38, 0x09}, {0x30, 0x0B}, {0xDD, 0x1B}, {0x4F, 0x18}, // 28 8 0 ] O
        {0x55, 0x16}, {0xDB, 0x1A}, {0x49, 0x17}, {0x50, 0x19}, // 32 U [ I P
        {0x0D, 0x1C}, {0x4C, 0x26}, {0x4A, 0x24}, {0xDE, 0x28}, // 36 Return L J '
        {0x4B, 0x25}, {0xBA, 0x27}, {0xDC, 0x2B}, {0xBC, 0x33}, // 40 K ; \ ,
        {0xBF, 0x35}, {0x4E, 0x31}, {0x4D, 0x32}, {0xBE, 0x34}, // 44 / N M .
        {0x09, 0x0F}, {0x20, 0x39}, {0xC0, 0x29}, {0x08, 0x0E}, // 48 Tab Space ` Delete
        {0x0D, 0x9C}, {0x1B, 0x01}, kNoKey,       kNoKey,       // 52 Enter (PowerBook) Esc
        kNoKey,       kNoKey,       kNoKey,       kNoKey,       // 56 (modifiers: from the event's modifiers)
        kNoKey,       kNoKey,       kNoKey,       kNoKey,       // 60
        kNoKey,       {0x6E, 0x53}, kNoKey,       {0x6A, 0x37}, // 64 keypad . *
        kNoKey,       {0x6B, 0x4E}, kNoKey,       {0x0C, 0x45}, // 68 keypad + Clear
        kNoKey,       kNoKey,       kNoKey,       {0x6F, 0xB5}, // 72 keypad /
        {0x0D, 0x9C}, kNoKey,       {0x6D, 0x4A}, kNoKey,       // 76 keypad Enter, keypad -
        kNoKey,       kNoKey,       {0x60, 0x52}, {0x61, 0x4F}, // 80 keypad 0 1
        {0x62, 0x50}, {0x63, 0x51}, {0x64, 0x4B}, {0x65, 0x4C}, // 84 keypad 2 3 4 5
        {0x66, 0x4D}, {0x67, 0x47}, kNoKey,       {0x68, 0x48}, // 88 keypad 6 7, 8
        {0x69, 0x49}, kNoKey,       kNoKey,       kNoKey,       // 92 keypad 9
        {0x74, 0x3F}, {0x75, 0x40}, {0x76, 0x41}, {0x72, 0x3D}, // 96 F5 F6 F7 F3
        {0x77, 0x42}, {0x78, 0x43}, kNoKey,       {0x7A, 0x57}, // 100 F8 F9, F11
        kNoKey,       kNoKey,       kNoKey,       kNoKey,       // 104
        kNoKey,       {0x79, 0x44}, kNoKey,       {0x7B, 0x58}, // 108 F10, F12
        kNoKey,       kNoKey,       {0x2D, 0xD2}, {0x24, 0xC7}, // 112 Help (Insert) Home
        {0x21, 0xC9}, {0x2E, 0xD3}, {0x73, 0x3E}, {0x23, 0xCF}, // 116 PageUp ForwardDelete F4 End
        {0x71, 0x3C}, {0x22, 0xD1}, {0x70, 0x3B}, {0x25, 0xCB}, // 120 F2 PageDown F1 Left
        {0x27, 0xCD}, {0x28, 0xD0}, {0x26, 0xC8}, kNoKey,       // 124 Right Down Up
    };
    return code >= 0 && code < 128 ? kKeys[code] : kNoKey;
}

constexpr unsigned kControlMask = ControlKey | static_cast<unsigned>(rightControlKey) | cmdKey;
constexpr unsigned kShiftMask = shiftKey | static_cast<unsigned>(rightShiftKey);
constexpr unsigned kOptionMask = optionKey | static_cast<unsigned>(rightOptionKey);

struct Modifier {
    std::uint16_t mask;
    std::uint8_t virtual_key;
    std::uint8_t scan_code;
};
// Command is the Mac's Control for a player (Command-click, Command-key): both are the game's Ctrl.
constexpr Modifier kModifiers[] = {
    {kShiftMask, 0x10, 0x2A},
    {kControlMask, 0x11, 0x1D},
    {kOptionMask, 0x12, 0x38},
};

constexpr std::uint32_t kTicksPerSecond = 60;

std::uint64_t TicksToMs(std::uint64_t ticks)
{
    return ticks * 1000 / kTicksPerSecond;
}

unsigned ShiftBits(short modifiers)
{
    unsigned shift = 0;
    if (modifiers & kShiftMask)
        shift |= host::kShiftShift;
    if (modifiers & kControlMask)
        shift |= host::kShiftCtrl;
    if (modifiers & kOptionMask)
        shift |= host::kShiftAlt;
    return shift;
}

// A 4 x 4 ordered dither: the threshold (0..255) each pixel's luminance is compared with.
constexpr std::uint8_t kBayer[4][4] = {
    {8, 136, 40, 168},
    {200, 72, 232, 104},
    {56, 184, 24, 152},
    {248, 120, 216, 88},
};

#if defined(VERITY_TRACE)
// Test runs: input from a script, "classic-test.txt" in the data folder, so an unattended run clicks and types at
// exact frame coordinates (an emulator's mouse is relative, and the Mac accelerates it). One step a line, at a time
// in milliseconds since start-up:
//   <ms> click <x> <y>     the left button pressed and released at frame point (x, y)
//   <ms> click npc <id>    the same on the nearest npc of record <id> on the screen, where it is then (talking)
//   <ms> walk npc <id> [max]    to the free tile beside one the player reaches first, clicking again after each walk
//                          the game takes until the player is beside one of them, or no way is found (ScriptWalk)
//   <ms> face npc <id>     the arrow toward it, pressed briefly (the player turns to it)
//   <ms> click dialog next|back  the open quest dialog's right (next page, OK) or left (page before, Cancel) button
//   <ms> click tile <x> <y>     the left button on map tile (x, y), where it is on the screen then (a chest)
//   <ms> walk tile <x> <y> [max]    the same to map tile (x, y), by way of nearer tiles if it is further than one
//                          walk, until the player is on it or a warp has taken the player to another map
//   <ms> walk beside <x> <y> [max]  the same to the free tile beside map tile (x, y) the player reaches first
//   <ms> attack npc <id> [max]  walk beside the nearest of them, face it, tap Ctrl; again as they move, until
//                          one dies (ScriptAttack); the keys and clicks one a pass, as the other steps'
//   <ms> move <x> <y>      move to game coordinates without clicking
//   <ms> key <name>        Return, Tab, Escape, Space, Back, Left, Right, Up, Down, F1..F12
//   <ms> type <text>       the text, a key at a time (letters, digits, space, . , - and shifted letters)
//   <ms> hold <name> <ms>  a key held down for a time (walking; Ctrl attacks)
//   <ms> mem               the memory line (TraceMemory) at that time
//   <ms> wait frame [max]  until the game has shown its first frame
//   <ms> wait change [max] until the shown frame differs from what it was when the wait began
//   <ms> wait data [max]   until bytes from the server arrive
//   <ms> wait quiet <ms> [max]  until no bytes have come from the server for that long (a load has finished)
//   <ms> wait still <ms> [max]  until the shown frame has not changed for that long (the screen has settled)
//   <ms> wait box|chest|dialog [max]  until the game shows a message box, a chest's window, a quest dialog
//   <ms> wait closed [max]      until none of those is up
//   <ms> wait stand [max]       until the player stands still (a walk the game took on has ended)
//   <ms> wait map <id> [max]    until the player stands on map <id> (after a warp)
//   <ms> wait npc <id> [max]    until npc <id> is on the screen (its graphics read)
// On the map the frame never keeps still (animated tiles, npcs), so there the game-state waits are the ones.
// Lines starting with # are comments. Each key or button goes down and comes up on later loop passes, as typed.
// A wait holds the script until its event (or its max, in milliseconds, if given); the steps after it then keep
// their spacing from the moment it ended, so a script runs as fast as the game and the line allow.
enum class ScriptWait { kNone, kFrame, kChange, kData, kQuiet, kStill, kGame, kPursue, kCursor };

struct ScriptStep {
    std::uint64_t at_ms;
    host::Event event;
    bool memory = false; // a "mem" step: no event, the memory line
    ScriptWait wait = ScriptWait::kNone;
    std::uint64_t quiet_ms = 0;
    std::uint64_t max_ms = 0; // 0: no limit
    std::string text;         // the line, for the trace
    int target = -1;          // a ScriptTarget: the point or key found when the step is due (ScriptLocate)
    int target_npc = 0;       // the npc's record, or a tile's x
    int target_y = 0;         // a tile's y
    bool locate = false;      // the step that looks it up; the steps after it with the same target reuse it
    int state = 0;            // kGame: the ScriptState waited for, and its map
    int state_arg = 0;
    int pointer = 0;          // a ScriptPointer step: the Mac's own pointer moved, or its button posted
};

// "pointer" and "press" steps work the Mac's own mouse, not the game's events: the pointer goes to a point of the
// window (event.x, event.y: the window's own coordinates) through the low-memory mouse globals, as a mouse driver
// moves it, and the button is posted as the Event Manager's mouseDown and mouseUp. The game then takes them through
// the host's own path (GetNextEvent, GlobalToLocal, ScreenToFrame), the one a player's mouse takes: a test of where
// clicks land against what the pointer shows.
enum ScriptPointer { kPointerNone, kPointerMove, kPointerDown, kPointerUp };

void MovePointerTo(WindowPtr window, int x, int y)
{
    GrafPtr saved;
    GetPort(&saved);
    SetPort(window);
    Point point;
    point.h = static_cast<short>(x);
    point.v = static_cast<short>(y);
    LocalToGlobal(&point);
    SetPort(saved);
    // MTemp, RawMouse and Mouse (Inside Macintosh, the cursor's low-memory globals), then CrsrNew = CrsrCouple: the
    // cursor task moves the pointer there at the next tick.
    for (const std::uintptr_t global : {0x828U, 0x82CU, 0x830U}) {
        auto* const where = reinterpret_cast<volatile short*>(global);
        where[0] = point.v;
        where[1] = point.h;
    }
    *reinterpret_cast<volatile char*>(0x8CE) = *reinterpret_cast<volatile char*>(0x8CF);
}

// The button for a "press" step. On the 68k, _PostEvent is a register-based trap that Retro68's 68000 libraries have
// no glue for: A0 the event's kind, D0 its message.
void PostButton(bool down)
{
    const short what = down ? mouseDown : mouseUp;
#if defined(__powerpc__) || defined(__ppc__)
    PostEvent(what, 0);
#else
    asm volatile("movea.w %0,%%a0\n\tmoveq #0,%%d0\n\t.short 0xA02F" : : "d"(what) : "a0", "d0", "cc", "memory");
#endif
}

// What the waits watch: bytes from the server (ScriptNoteData) and a checksum of the shown frame (Present).
unsigned long g_script_data = 0;
unsigned long g_script_data_tick = 0;
std::uint32_t g_script_frame_sum = 0;
unsigned long g_script_frame_tick = 0; // when the frame last changed

std::vector<ScriptStep> g_script;
// Where the script last moved the mouse (a map click's button waits until the game's cursor tile is under it).
int g_script_mouse_x = -1;
int g_script_mouse_y = -1;
std::size_t g_script_next = 0;
bool g_script_loaded = false;

// The Mac key code whose virtual key is `virtual_key` (kKeys), or -1.
int MacCodeForVirtualKey(int virtual_key)
{
    for (int code = 0; code < 128; ++code)
        if (KeyFromMac(code).virtual_key == virtual_key)
            return code;
    return -1;
}

int VirtualKeyForName(const std::string& name)
{
    static const struct {
        const char* name;
        int virtual_key;
    } kNames[] = {{"Return", 0x0D}, {"Tab", 0x09},  {"Escape", 0x1B}, {"Space", 0x20}, {"Back", 0x08},
                  {"Left", 0x25},   {"Up", 0x26},   {"Right", 0x27},  {"Down", 0x28},  {"F1", 0x70},
                  {"F2", 0x71},     {"F3", 0x72},   {"F4", 0x73},     {"F5", 0x74},    {"F6", 0x75},
                  {"F7", 0x76},     {"F8", 0x77},   {"F9", 0x78},     {"F10", 0x79},   {"F11", 0x7A},
                  {"F12", 0x7B},    {"Ctrl", 0x11}};
    for (const auto& entry : kNames)
        if (name == entry.name)
            return entry.virtual_key;
    return 0;
}

void AddKey(std::uint64_t at_ms, int virtual_key, std::uint64_t held_ms, unsigned shift)
{
    KeyCodes keys;
    if (virtual_key == 0x11) {
        keys = {0x11, 0x1D}; // Ctrl, a modifier with no key code of its own (kModifiers): the game's attack
        shift |= host::kShiftCtrl;
    } else {
        const int code = MacCodeForVirtualKey(virtual_key);
        if (code < 0)
            return;
        keys = KeyFromMac(code);
    }
    host::Event key;
    key.type = host::EventType::kKeyDown;
    key.virtual_key = keys.virtual_key;
    key.scan_code = keys.scan_code;
    key.shift = shift;
    g_script.push_back({at_ms, key});
    key.type = host::EventType::kKeyUp;
    if (virtual_key == 0x11)
        key.shift = 0; // Ctrl released
    g_script.push_back({at_ms + held_ms, key});
}

// A key going down or up, as AddKey sends it (Ctrl a modifier with its shift bit).
host::Event ScriptKey(int virtual_key, bool down)
{
    host::Event key;
    key.type = down ? host::EventType::kKeyDown : host::EventType::kKeyUp;
    if (virtual_key == 0x11) {
        key.virtual_key = 0x11;
        key.scan_code = 0x1D;
        key.shift = down ? host::kShiftCtrl : 0U;
    } else {
        const int code = MacCodeForVirtualKey(virtual_key);
        const KeyCodes keys = code >= 0 ? KeyFromMac(code) : kNoKey;
        key.virtual_key = keys.virtual_key;
        key.scan_code = keys.scan_code;
    }
    return key;
}

void AddShift(std::uint64_t at_ms, bool down)
{
    host::Event key;
    key.type = down ? host::EventType::kKeyDown : host::EventType::kKeyUp;
    key.virtual_key = 0x10;
    key.scan_code = 0x2A;
    key.shift = down ? host::kShiftShift : 0U;
    g_script.push_back({at_ms, key});
}

void LoadScript()
{
    g_script_loaded = true;
    std::FILE* file = std::fopen("classic-test.txt", "r");
    if (!file)
        return;
    char line[256];
    while (std::fgets(line, sizeof line, file)) {
        unsigned long at = 0;
        char verb[16] = {};
        int used = 0;
        if (line[0] == '#' || std::sscanf(line, "%lu %15s %n", &at, verb, &used) < 2)
            continue;
        std::string rest(line + used);
        while (!rest.empty() && (rest.back() == '\n' || rest.back() == '\r'))
            rest.pop_back();
        const std::string action = verb;
        int npc_id = 0;
        char button[8] = {};
        const bool dialog_button = action == "click" && std::sscanf(rest.c_str(), "dialog %7s", button) == 1 &&
                                   (std::strcmp(button, "next") == 0 || std::strcmp(button, "back") == 0);
        int tile_x = 0;
        int tile_y = 0;
        const bool click_tile = action == "click" && std::sscanf(rest.c_str(), "tile %d %d", &tile_x, &tile_y) == 2;
        const bool walk_tile = action == "walk" && std::sscanf(rest.c_str(), "tile %d %d", &tile_x, &tile_y) == 2;
        const bool walk_beside = action == "walk" && std::sscanf(rest.c_str(), "beside %d %d", &tile_x, &tile_y) == 2;
        const bool walk_npc = action == "walk" && std::sscanf(rest.c_str(), "npc %d", &npc_id) == 1;
        if (walk_tile || walk_beside || walk_npc) {
            // A walk goes on (clicks again) until the player is there: ScriptWalk.
            unsigned long max_ms = 0;
            std::sscanf(rest.c_str(), walk_npc ? "npc %*d %lu" : "%*s %*d %*d %lu", &max_ms);
            ScriptStep step{at, host::Event{}};
            step.wait = ScriptWait::kPursue;
            step.target = static_cast<int>(walk_tile     ? ScriptTarget::kWalkTile
                                           : walk_beside ? ScriptTarget::kBesideTile
                                                         : ScriptTarget::kBesideNpc);
            step.target_npc = walk_npc ? npc_id : tile_x;
            step.target_y = tile_y;
            step.max_ms = max_ms;
            step.text = "walk " + rest;
            g_script.push_back(step);
            continue;
        }
        if (dialog_button || click_tile ||
            ((action == "click" || action == "face") && std::sscanf(rest.c_str(), "npc %d", &npc_id) == 1)) {
            const ScriptTarget target = dialog_button        ? (std::strcmp(button, "next") == 0
                                                                    ? ScriptTarget::kDialogNext
                                                                    : ScriptTarget::kDialogBack)
                                        : click_tile        ? ScriptTarget::kTile
                                        : action == "click" ? ScriptTarget::kNpc
                                                            : ScriptTarget::kTowardNpc;
            ScriptStep step{at, host::Event{}};
            step.target = static_cast<int>(target);
            step.target_npc = click_tile ? tile_x : npc_id;
            step.target_y = tile_y;
            step.text = action + " " + rest;
            if (target == ScriptTarget::kTowardNpc) {
                step.event.type = host::EventType::kKeyDown;
                step.locate = true;
                g_script.push_back(step);
                step.event.type = host::EventType::kKeyUp;
                step.locate = false;
                step.at_ms = at + 80;
                g_script.push_back(step);
            } else {
                step.event.type = host::EventType::kMouseMove;
                step.locate = true;
                g_script.push_back(step);
                step.locate = false;
                if (target == ScriptTarget::kTile) {
                    // On the map the game acts on its cursor tile, which it works out after the move in its own
                    // time: the button waits for it (ScriptCursorAt).
                    ScriptStep cursor{at + 10, host::Event{}};
                    cursor.wait = ScriptWait::kCursor;
                    cursor.max_ms = 1000;
                    cursor.text = "cursor for " + step.text;
                    g_script.push_back(cursor);
                }
                step.event.type = host::EventType::kMouseDown;
                step.event.shift = host::kShiftLeft;
                step.at_ms = at + 50;
                g_script.push_back(step);
                step.event.type = host::EventType::kMouseUp;
                step.event.shift = 0;
                step.at_ms = at + 150;
                g_script.push_back(step);
            }
            continue;
        }
        if (action == "attack" && std::sscanf(rest.c_str(), "npc %d", &npc_id) == 1) {
            unsigned long max_ms = 0;
            std::sscanf(rest.c_str(), "npc %*d %lu", &max_ms);
            ScriptStep step{at, host::Event{}};
            step.wait = ScriptWait::kPursue;
            step.state_arg = npc_id;
            step.max_ms = max_ms;
            step.text = "attack " + rest;
            g_script.push_back(step);
            continue;
        }
        if (action == "click" || action == "move") {
            int x = 0;
            int y = 0;
            if (std::sscanf(rest.c_str(), "%d %d", &x, &y) != 2)
                continue;
            host::Event mouse;
            mouse.x = x;
            mouse.y = y;
            mouse.type = host::EventType::kMouseMove;
            g_script.push_back({at, mouse});
            if (action == "move")
                continue;
            mouse.type = host::EventType::kMouseDown;
            mouse.shift = host::kShiftLeft;
            g_script.push_back({at + 50, mouse});
            mouse.type = host::EventType::kMouseUp;
            mouse.shift = 0;
            g_script.push_back({at + 150, mouse});
        } else if (action == "pointer" || action == "press") {
            ScriptStep step{at, host::Event{}};
            step.text = action + " " + rest;
            if (action == "pointer") {
                if (std::sscanf(rest.c_str(), "%d %d", &step.event.x, &step.event.y) != 2)
                    continue;
                step.pointer = kPointerMove;
                g_script.push_back(step);
            } else {
                step.pointer = kPointerDown;
                g_script.push_back(step);
                step.pointer = kPointerUp;
                step.at_ms = at + 150;
                g_script.push_back(step);
            }
        } else if (action == "mem") {
            g_script.push_back({at, host::Event{}, true});
        } else if (action == "wait") {
            char what[16] = {};
            unsigned long first = 0;
            unsigned long second = 0;
            const int got = std::sscanf(rest.c_str(), "%15s %lu %lu", what, &first, &second);
            ScriptStep step{at, host::Event{}};
            const std::string kind = what;
            step.wait = kind == "frame"    ? ScriptWait::kFrame
                        : kind == "change" ? ScriptWait::kChange
                        : kind == "data"   ? ScriptWait::kData
                        : kind == "quiet"  ? ScriptWait::kQuiet
                        : kind == "still"  ? ScriptWait::kStill
                                           : ScriptWait::kNone;
            static const struct {
                const char* name;
                ScriptState state;
            } kStates[] = {{"box", ScriptState::kBox},       {"chest", ScriptState::kChest},
                           {"dialog", ScriptState::kDialog}, {"closed", ScriptState::kClosed},
                           {"stand", ScriptState::kStand},   {"map", ScriptState::kMap},
                           {"npc", ScriptState::kNpc}};
            for (const auto& entry : kStates)
                if (kind == entry.name) {
                    step.wait = ScriptWait::kGame;
                    step.state = static_cast<int>(entry.state);
                }
            if (step.wait == ScriptWait::kNone)
                continue;
            if (step.wait == ScriptWait::kGame) {
                if (static_cast<ScriptState>(step.state) == ScriptState::kMap ||
                    static_cast<ScriptState>(step.state) == ScriptState::kNpc) {
                    step.state_arg = static_cast<int>(first);
                    step.max_ms = got >= 3 ? second : 0;
                } else {
                    step.max_ms = got >= 2 ? first : 0;
                }
                step.text = "wait " + rest;
                g_script.push_back(step);
                continue;
            }
            if (step.wait == ScriptWait::kQuiet || step.wait == ScriptWait::kStill) {
                step.quiet_ms = got >= 2 ? first : 500;
                step.max_ms = got >= 3 ? second : 0;
            } else {
                step.max_ms = got >= 2 ? first : 0;
            }
            step.text = "wait " + rest;
            g_script.push_back(step);
        } else if (action == "key") {
            AddKey(at, VirtualKeyForName(rest), 80, 0);
        } else if (action == "hold") {
            char name[16] = {};
            unsigned long held = 0;
            if (std::sscanf(rest.c_str(), "%15s %lu", name, &held) == 2)
                AddKey(at, VirtualKeyForName(name), held, 0);
        } else if (action == "type") {
            std::uint64_t when = at;
            for (const char c : rest) {
                const bool upper = std::isupper(static_cast<unsigned char>(c)) != 0;
                int virtual_key = std::toupper(static_cast<unsigned char>(c));
                if (c == ' ')
                    virtual_key = 0x20;
                else if (c == '.')
                    virtual_key = 0xBE;
                else if (c == ',')
                    virtual_key = 0xBC;
                else if (c == '-')
                    virtual_key = 0xBD;
                if (upper)
                    AddShift(when, true);
                AddKey(when + 20, virtual_key, 60, upper ? host::kShiftShift : 0U);
                if (upper)
                    AddShift(when + 100, false);
                when += 160;
            }
        }
    }
    std::fclose(file);
    std::stable_sort(g_script.begin(), g_script.end(),
                     [](const ScriptStep& a, const ScriptStep& b) { return a.at_ms < b.at_ms; });
}

// Test runs: the application heap's free memory and largest block, and on the 68000 the code segments in memory
// (CODE resources loaded) with their total size: what the segment map keeps out.
void TraceMemory()
{
    std::string line = "mem: free " + std::to_string(FreeMem() / 1024) + " KB, largest " +
                       std::to_string(MaxBlock() / 1024) + " KB";
#if !defined(__powerpc__) && !defined(__ppc__)
    long code = 0;
    std::string loaded;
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
        if (id == 0)
            continue; // the jump table
        // Locked: in use; otherwise unloaded but not yet purged (marked ~).
        const bool in_use = (HGetState(segment) & 0x80) != 0;
        if (in_use)
            code += GetHandleSize(segment);
        loaded += (in_use ? " " : " ~") + std::to_string(id);
    }
    SetResLoad(true);
    line += "; code in use " + std::to_string(code / 1024) + " KB:" + loaded;
#endif
    Trace(line);
}

#if !defined(__powerpc__) && !defined(__ppc__)
// Test runs on the 68k: a sampling profile of start-up. A Time Manager task runs every 20 ms; from its interrupt's
// stack it takes the interrupted program counter (the first word that reads as a supervisor-mode status register
// with no interrupt mask, followed by an even address inside the application heap) and keeps it. TraceProfile, at
// the first frame, gives the code segments' 256-byte stretches that hold the most samples, as segment id + offset
// into the CODE resource (40-byte header; tools map it to a function with the linked ELF).
struct ProfileTask {
    TMTask task;
};
ProfileTask g_profile_task;
constexpr int kProfileSamples = 4096;
std::uint32_t g_profile_pc[kProfileSamples];
volatile int g_profile_count = 0;
volatile long g_profile_ticks = 0;
std::uint32_t g_heap_low = 0;
std::uint32_t g_heap_high = 0;

void ProfileTick()
{
    std::uint16_t* sp;
    asm volatile("move.l %%sp,%0" : "=r"(sp));
    ++g_profile_ticks;
    for (int i = 0; i < 160; ++i) {
        const std::uint16_t status = sp[i];
        if ((status & 0xF700) != 0x2000)
            continue; // supervisor bit, no interrupt mask (an application's own state)
        const std::uint32_t pc = ((static_cast<std::uint32_t>(sp[i + 1]) << 16) | sp[i + 2]) & 0x00FFFFFF;
        if ((pc & 1) == 0 && pc >= g_heap_low && pc < g_heap_high) {
            if (g_profile_count < kProfileSamples)
                g_profile_pc[g_profile_count++] = pc;
            break;
        }
    }
    PrimeTime(reinterpret_cast<QElemPtr>(&g_profile_task.task), 20);
}

void StartProfile()
{
    THz zone = ApplicationZone();
    g_heap_low = reinterpret_cast<std::uint32_t>(&zone->heapData) & 0x00FFFFFF;
    g_heap_high = reinterpret_cast<std::uint32_t>(zone->bkLim) & 0x00FFFFFF;
    std::memset(&g_profile_task, 0, sizeof g_profile_task);
    g_profile_task.task.tmAddr = reinterpret_cast<ProcPtr>(&ProfileTick);
    InsTime(reinterpret_cast<QElemPtr>(&g_profile_task.task));
    PrimeTime(reinterpret_cast<QElemPtr>(&g_profile_task.task), 20);
}

void TraceProfile()
{
    RmvTime(reinterpret_cast<QElemPtr>(&g_profile_task.task));
    const int count = g_profile_count;
    // Each sample as (segment id, offset in its CODE resource), 256-byte buckets.
    std::vector<std::pair<std::uint32_t, int>> buckets; // (id << 24 | offset / 256, samples)
    int outside = 0;
    SetResLoad(false);
    const short segments = Count1Resources('CODE');
    struct Range {
        short id;
        std::uint32_t low;
        std::uint32_t high;
    };
    std::vector<Range> ranges;
    for (short index = 1; index <= segments; ++index) {
        Handle segment = Get1IndResource('CODE', index);
        if (segment == nullptr || *segment == nullptr)
            continue;
        short id;
        ResType type;
        Str255 name;
        GetResInfo(segment, &id, &type, name);
        const std::uint32_t low = reinterpret_cast<std::uint32_t>(StripAddress(*segment));
        ranges.push_back({id, low, low + static_cast<std::uint32_t>(GetHandleSize(segment))});
    }
    SetResLoad(true);
    for (int i = 0; i < count; ++i) {
        const std::uint32_t pc = g_profile_pc[i];
        bool found = false;
        for (const Range& range : ranges) {
            if (pc >= range.low && pc < range.high) {
                const std::uint32_t key = (static_cast<std::uint32_t>(range.id) << 24) | ((pc - range.low) >> 8);
                auto at = std::find_if(buckets.begin(), buckets.end(), [key](const auto& b) { return b.first == key; });
                if (at == buckets.end())
                    buckets.emplace_back(key, 1);
                else
                    ++at->second;
                found = true;
                break;
            }
        }
        if (!found)
            ++outside;
    }
    std::sort(buckets.begin(), buckets.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    Trace("profile: " + std::to_string(g_profile_ticks) + " ticks, " + std::to_string(count) + " in the heap, " +
          std::to_string(outside) + " outside code");
    std::string line;
    char text[24];
    for (std::size_t i = 0; i < buckets.size() && i < 24; ++i) {
        std::snprintf(text, sizeof text, " %u:%lx=%d", static_cast<unsigned>(buckets[i].first >> 24),
                      static_cast<unsigned long>((buckets[i].first & 0xFFFFFF) << 8), buckets[i].second);
        line += text;
        if (i % 8 == 7) {
            Trace("prof" + line);
            line.clear();
        }
    }
    if (!line.empty())
        Trace("prof" + line);
}

// Test runs ("mem" script steps) on a 24-bit Memory Manager (the SE's): the application heap's blocks walked from
// the zone header (Inside Macintosh II-23): the totals of the relocatable and the non-relocatable blocks, and the
// largest blocks in KB (r: relocatable, n: not), to tell what takes the room.
void TraceHeapBlocks()
{
    THz zone = ApplicationZone();
    auto* block = reinterpret_cast<std::uint8_t*>(&zone->heapData);
    auto* const limit = reinterpret_cast<std::uint8_t*>(zone->bkLim);
    long relocatable = 0;
    long fixed = 0;
    long count = 0;
    std::vector<long> largest_fixed;
    std::vector<long> largest_relocatable;
    long bucket_count[4] = {};
    long bucket_bytes[4] = {}; // fixed blocks under 1 KB, under 8 KB, under 64 KB, larger
    while (block < limit && count < 20000) {
        std::uint32_t header;
        std::memcpy(&header, block, sizeof header);
        const long size = static_cast<long>(header & 0x00FFFFFF);
        const unsigned tag = (header >> 30) & 3;
        if (size < 12)
            break; // not a 24-bit heap, or a damaged one
        if (tag == 1) {
            fixed += size;
            largest_fixed.push_back(size);
            const int bucket = size < 1024 ? 0 : size < 8192 ? 1 : size < 65536 ? 2 : 3;
            ++bucket_count[bucket];
            bucket_bytes[bucket] += size;
        } else if (tag == 2) {
            relocatable += size;
            largest_relocatable.push_back(size);
        }
        block += size;
        ++count;
    }
    std::sort(largest_fixed.begin(), largest_fixed.end(), [](long a, long b) { return a > b; });
    Trace("heap: " + std::to_string(count) + " blocks, relocatable " + std::to_string(relocatable / 1024) +
          " KB, fixed " + std::to_string(fixed / 1024) + " KB");
    std::string line = "fixed <1K <8K <64K more:";
    for (int i = 0; i < 4; ++i)
        line += " " + std::to_string(bucket_count[i]) + "=" + std::to_string(bucket_bytes[i] / 1024) + "K";
    Trace(line);
    line = "fixed largest KB:";
    for (std::size_t i = 0; i < largest_fixed.size() && i < 24; ++i)
        line += " " + std::to_string(largest_fixed[i] / 1024);
    Trace(line);
    std::sort(largest_relocatable.begin(), largest_relocatable.end(), [](long a, long b) { return a > b; });
    line = "relocatable " + std::to_string(largest_relocatable.size()) + ", largest KB:";
    for (std::size_t i = 0; i < largest_relocatable.size() && i < 40; ++i)
        line += " " + std::to_string(largest_relocatable[i] / 1024);
    Trace(line);
}
#endif
#endif

} // namespace

struct MacHost::Impl {
#if defined(VERITY_MAC_AUDIO)
    MacAudio audio;
#endif
    WindowPtr window = nullptr;
    int view_width = 0;
    int view_height = 0;
    // The viewport's top left in the game's client area (the frame's middle columns on a screen narrower than it).
    int origin_x = 0;
    int origin_y = 0;
    // The window's picture as 1 bit a pixel, kept between frames: a Present copies only what changed.
    BitMap mono{};
    std::vector<unsigned char> mono_bits;
    bool copy_all = true;
    // Luminance of a 16-bit pixel, split by byte (the channels are linear in the pixel's bits): the high byte's
    // share plus the low byte's, scaled by 256.
    std::uint16_t luminance_high[256]{};
    std::uint16_t luminance_low[256]{};
    gfx::PixelFormat luminance_format{};
    short modifiers = 0;
    bool suspended = false;
    Point mouse{-1, -1};
    Point frame_mouse{-1, -1};
    bool remap_mouse = false;
    bool mouse_down = false;
    std::uint32_t start_ticks = 0;
    bool exit_sent = false;
    // A colour screen with 32-Bit QuickDraw (direct pixels): the frame shown in colour, as Verity shows it, through
    // a 16-bit 555 pixel map QuickDraw copies to whatever depth the screen has. Else the 1-bit picture above.
    bool colour = false;
    PixMap colour_map{};
    std::vector<std::uint16_t> colour_bits;
    // A 1-bit screen smaller than the frame (the compact Macs' 512 x 342): the whole screen, the menu bar hidden
    // (its height kept in g_hidden_menu_bar to give back), and the frame shown in pieces (classic/ScreenLayout.h).
    bool layout = false;
    ScreenPiece pieces[kMostPieces]{};
    int piece_count = 0;
    ScreenPhase last_phase = ScreenPhase::kOther; // the phase and map pass count at the last Present
    unsigned short last_passes = 0;
    // The last picture of each small piece off the game's screen (a button moved apart from its place in the frame),
    // shown again while a window covers its part of the frame (ScreenPiece::kept).
    struct KeptPicture {
        ScreenPiece piece{};
        std::vector<unsigned char> bits;
    };
    KeptPicture kept_pictures[kMostPieces];

    // The frame's point under the screen's point (h, v): through the topmost piece holding it (not a kept picture:
    // its part of the frame is the window's).
    void ScreenToFrame(int h, int v, int* x, int* y) const
    {
        for (int i = layout ? piece_count - 1 : -1; i >= 0; --i) {
            const ScreenPiece& piece = pieces[i];
            if (piece.kept)
                continue;
            if (h >= piece.dst_x && h < piece.dst_x + piece.width && v >= piece.dst_y && v < piece.dst_y + piece.height) {
                *x = h - piece.dst_x + piece.src_x;
                *y = v - piece.dst_y + piece.src_y;
                return;
            }
        }
        *x = h + origin_x;
        *y = v + origin_y;
    }

    // The pieces and mouse coordinates are relative to the game; the windowed primary also contains the caption.
    void PresentPieces(const gfx::PixelBuffer& frame, const gfx::Rect& area)
    {
        ScreenPiece next[kMostPieces];
        const ScreenPhase phase = ScreenPhaseNow();
        // Offscreen sheet loads can invalidate the display without drawing the loading popup again.
        if (phase == ScreenPhase::kCharacterSelect && phase == last_phase && !::classic::PopupCount() &&
            ::classic::LowResource() && ::classic::ShowingWorldLoad()) {
            if (copy_all) {
                copy_all = false;
                CopyToWindow(0, 0, static_cast<short>(view_height), static_cast<short>(view_width));
            }
            return;
        }
        // In the game, a Present with no map pass since the last one (a line of text drawn between frames: the
        // status line's clock) saw none of the windows the game draws each pass; its pieces stay as they were. Built
        // afresh, an open chest flickered between its own piece and a clipped view of it in the map's.
        const unsigned short passes = ::classic::MapCull().passes;
        const bool between_passes = phase == ScreenPhase::kGame && phase == last_phase && passes == last_passes &&
                                    ::classic::PopupCount() == 0 && piece_count > 0;
        // The game keeps no pictures (its pieces are never kept): their room goes back to the heap.
        if (phase == ScreenPhase::kGame && last_phase != ScreenPhase::kGame)
            for (KeptPicture& kept : kept_pictures)
                std::vector<unsigned char>().swap(kept.bits);
        last_phase = phase;
        last_passes = passes;
        const int count = between_passes ? piece_count
                                         : BuildScreenLayout(phase, ::classic::Popups(), ::classic::PopupCount(),
                                                             view_width, view_height, next);
        if (between_passes)
            std::copy(pieces, pieces + piece_count, next);
        ::classic::PopupCount() = 0;
        // The game's next map pass draws only what the map's piece shows (classic/MapCull.h).
        ::classic::MapCulling& culling = ::classic::MapCull();
        culling.active = phase == ScreenPhase::kGame && count > 0;
        if (culling.active) {
            culling.left = next[0].src_x;
            culling.top = next[0].src_y;
            culling.right = static_cast<short>(next[0].src_x + next[0].width);
            culling.bottom = static_cast<short>(next[0].src_y + next[0].height);
        }
        const bool moved = count != piece_count || std::memcmp(next, pieces, sizeof(ScreenPiece) * count) != 0;
        if (moved) {
            std::copy(next, next + count, pieces);
            piece_count = count;
            remap_mouse = true;
        }
        int top = view_height;
        int bottom = 0;
        int left = view_width;
        int right = 0;
#if defined(VERITY_MONO_SURFACES)
        // Project the changed rows onto the screen before clipping, so overlapping pieces are repainted together.
        const auto changed = ::classic::ChangedMenuRows();
        ::classic::MenuRows repaint;
        if (!moved && !copy_all && !changed.Empty()) {
            for (int i = 0; i < piece_count; ++i) {
                const auto& piece = pieces[i];
                const int first = std::max(0, changed.top - piece.src_y);
                const int end = std::min<int>(piece.height, changed.bottom - piece.src_y);
                if (first < end)
                    repaint.Include(piece.dst_y + first, piece.dst_y + end);
            }
        }
#endif
        for (int i = 0; i < piece_count; ++i) {
            const ScreenPiece& piece = pieces[i];
            const int bytes = std::min({(piece.width + 7) / 8, (view_width - piece.dst_x) / 8,
                                        (area.Width() - piece.src_x + 7) / 8});
            const int rows = std::min({static_cast<int>(piece.height), view_height - piece.dst_y,
                                       area.Height() - piece.src_y});
            if (bytes <= 0 || rows <= 0)
                continue;
            KeptPicture& kept = kept_pictures[i];
            const bool same_place = kept.piece.src_x == piece.src_x && kept.piece.src_y == piece.src_y &&
                                    kept.piece.width == piece.width && kept.piece.height == piece.height &&
                                    kept.piece.dst_x == piece.dst_x && kept.piece.dst_y == piece.dst_y;
            if (piece.kept) {
                // Its last picture, over whatever the pieces before it drew there (the screen's base).
                if (!same_place || kept.bits.size() != static_cast<std::size_t>(rows * bytes))
                    continue;
                for (int row = 0; row < rows; ++row)
                    std::memcpy(mono_bits.data() + static_cast<std::size_t>(piece.dst_y + row) * mono.rowBytes +
                                    piece.dst_x / 8,
                                kept.bits.data() + static_cast<std::size_t>(row) * bytes, bytes);
                if (top < bottom && top < piece.dst_y + rows && piece.dst_y < bottom && left < piece.dst_x + bytes * 8 &&
                    piece.dst_x < right) {
                    top = std::min<int>(top, piece.dst_y);
                    bottom = std::max(bottom, piece.dst_y + rows);
                    left = std::min<int>(left, piece.dst_x);
                    right = std::max(right, piece.dst_x + bytes * 8);
                }
                continue;
            }
            const int x0 = area.left + piece.src_x;
            const int x1 = x0 + bytes * 8;
            const int y0 = area.top + piece.src_y;
            const int y1 = y0 + rows;
            // A small piece off the game's screen keeps its picture, for when a window covers its part of the frame.
            if (i > 0 && phase != ScreenPhase::kGame && rows > 0 && bytes > 0 && rows * bytes <= 1024) {
                kept.piece = piece;
                kept.bits.resize(static_cast<std::size_t>(rows * bytes));
            }
            int first_row = y0;
            int end_row = y1;
#if defined(VERITY_MONO_SURFACES)
            if (!repaint.Empty()) {
                first_row = std::max(y0, y0 + repaint.top - piece.dst_y);
                end_row = std::min(y1, y0 + repaint.bottom - piece.dst_y);
            }
#endif
            for (int y = first_row; y < end_row; ++y) {
                const int screen_y = piece.dst_y + y - y0;
                unsigned char* out =
                    mono_bits.data() + static_cast<std::size_t>(screen_y) * mono.rowBytes + piece.dst_x / 8;
                if (ConvertRowTo(frame, y, x0, x1, out)) {
                    top = std::min(top, screen_y);
                    bottom = std::max(bottom, screen_y + 1);
                    left = std::min<int>(left, piece.dst_x);
                    right = std::max(right, piece.dst_x + bytes * 8);
                }
            }
            if (i > 0 && phase != ScreenPhase::kGame && kept.bits.size() == static_cast<std::size_t>(rows * bytes) &&
                kept.piece.src_x == piece.src_x && kept.piece.src_y == piece.src_y)
                for (int row = 0; row < rows; ++row)
                    std::memcpy(kept.bits.data() + static_cast<std::size_t>(row) * bytes,
                                mono_bits.data() + static_cast<std::size_t>(piece.dst_y + row) * mono.rowBytes +
                                    piece.dst_x / 8,
                                bytes);
        }
        if (moved || copy_all) {
            copy_all = false;
            CopyToWindow(0, 0, static_cast<short>(view_height), static_cast<short>(view_width));
        } else if (top < bottom) {
            CopyToWindow(static_cast<short>(top), static_cast<short>(left), static_cast<short>(bottom),
                         static_cast<short>(right));
        }
    }

    // The frame's pixels at row y, columns [x0, x1), as QuickDraw's 555 in the colour map.
    bool ConvertColourRow(const gfx::PixelBuffer& frame, int y, int x0, int x1, int row, int column)
    {
        std::uint16_t* out = colour_bits.data() + static_cast<std::size_t>(row) * view_width + column;
        unsigned changed = 0;
        const auto put = [&](std::uint16_t pixel) {
            changed |= *out ^ pixel;
            *out++ = pixel;
        };
        if (frame.format().bits_per_pixel == 32) {
            // Native 0x00RRGGBB on both 68k and PowerPC: unused, red, green, blue.
            const std::uint8_t* pixel = frame.Row(y) + static_cast<std::ptrdiff_t>(x0) * 4;
            for (int x = x0; x < x1; ++x, pixel += 4)
                put(static_cast<std::uint16_t>((pixel[1] >> 3) << 10 | (pixel[2] >> 3) << 5 | pixel[3] >> 3));
            return changed != 0;
        }
        const bool native = frame.format().storage == gfx::PixelFormat::kNative16;
        const std::uint8_t* in = frame.Row(y) + static_cast<std::ptrdiff_t>(x0) * 2;
        const bool is555 = frame.format().green_mask == 0x03E0U;
        for (int x = x0; x < x1; ++x, in += 2) {
            const unsigned value =
                native ? (static_cast<unsigned>(in[0]) << 8 | in[1]) : (static_cast<unsigned>(in[1]) << 8 | in[0]);
            put(static_cast<std::uint16_t>(is555 ? value : (((value >> 1) & 0x7FE0U) | (value & 0x1FU))));
        }
        return changed != 0;
    }

    void CopyColourToWindow(short top, short left, short bottom, short right)
    {
        GrafPtr saved;
        GetPort(&saved);
        SetPort(window);
        Rect box;
        SetRect(&box, left, top, right, bottom);
        CopyBits(reinterpret_cast<BitMap*>(&colour_map), &window->portBits, &box, &box, srcCopy, nullptr);
        SetPort(saved);
    }

    void BuildLuminance(const gfx::PixelFormat& format)
    {
        auto channel = [](std::uint32_t value, std::uint32_t mask) -> std::uint32_t {
            if (mask == 0)
                return 0;
            int shift = 0;
            while (!((mask >> shift) & 1U))
                ++shift;
            const std::uint32_t top = mask >> shift;
            return ((value & mask) >> shift) * 255U / top;
        };
        for (std::uint32_t byte = 0; byte < 256; ++byte) {
            for (int half = 0; half < 2; ++half) {
                const std::uint32_t value = half ? byte << 8 : byte;
                // The channels' sums are not split exactly by byte when a channel straddles the bytes (565 green):
                // each byte's bits contribute their own weight, so the parts still add up to the whole.
                const std::uint32_t r = channel(value, format.red_mask);
                const std::uint32_t g = channel(value, format.green_mask);
                const std::uint32_t b = channel(value, format.blue_mask);
                const auto luminance = static_cast<std::uint16_t>(77 * r + 150 * g + 29 * b);
                (half ? luminance_high : luminance_low)[byte] = luminance;
            }
        }
        luminance_format = format;
    }

    // Write [x0, x1) into the mono bitmap; true when any byte changed.
    bool ConvertRowTo(const gfx::PixelBuffer& frame, int y, int x0, int x1, unsigned char* out)
    {
        const int frame_width = frame.width();
        bool changed = false;
        if (frame.mono()) {
            // The frame's ink plane is already the picture: copy its bits, shifted to the viewport's edge.
            const std::uint8_t* ink = frame.InkRow(y);
            if ((x0 & 7) == 0 && x1 <= frame_width) {
                const auto size = static_cast<std::size_t>((x1 - x0) >> 3);
                ink += x0 >> 3;
                if (std::memcmp(out, ink, size) == 0)
                    return false;
                std::memcpy(out, ink, size);
                return true;
            }
            for (int x = x0; x < x1; x += 8) {
                const int byte = x >> 3;
                const unsigned pair = (static_cast<unsigned>(ink[byte]) << 8) | ink[byte + 1];
                unsigned bits = ((pair << (x & 7)) >> 8) & 0xFFU;
                if (x + 8 > frame_width)
                    bits &= 0xFFU << (x + 8 - frame_width);
                if (*out != bits) {
                    *out = static_cast<unsigned char>(bits);
                    changed = true;
                }
                ++out;
            }
            return changed;
        }
        const std::uint8_t* threshold = kBayer[y & 3];
        if (frame.format().bits_per_pixel == 32) {
            const std::uint8_t* pixel = frame.Row(y) + static_cast<std::ptrdiff_t>(x0) * 4;
            for (int x = x0; x < x1; x += 8) {
                unsigned bits = 0;
                for (int bit = 0; bit < 8; ++bit, pixel += 4) {
                    bits <<= 1;
                    if (x + bit < frame_width &&
                        ((77U * pixel[1] + 150U * pixel[2] + 29U * pixel[3]) >> 8) < threshold[(x + bit) & 3])
                        bits |= 1U; // black
                }
                if (*out != bits) {
                    *out = static_cast<unsigned char>(bits);
                    changed = true;
                }
                ++out;
            }
            return changed;
        }
        const std::uint8_t* in = frame.Row(y) + static_cast<std::ptrdiff_t>(x0) * 2;
        // Which byte holds the low half of a pixel: the first (Verity's little-endian storage) or the second (the
        // Mac's own order, PixelFormat::kNative16).
        const int low = frame.format().storage == gfx::PixelFormat::kNative16 ? 1 : 0;
        for (int x = x0; x < x1; x += 8) {
            unsigned bits = 0;
            for (int bit = 0; bit < 8; ++bit) {
                bits <<= 1;
                if (x + bit < frame_width) {
                    const unsigned luminance = (luminance_low[in[low]] + luminance_high[in[1 - low]]) >> 8;
                    if (luminance < threshold[(x + bit) & 3])
                        bits |= 1U; // black
                }
                in += 2;
            }
            if (*out != bits) {
                *out = static_cast<unsigned char>(bits);
                changed = true;
            }
            ++out;
        }
        return changed;
    }

    void Redraw(short top = 0)
    {
        const auto bottom = static_cast<short>(view_height);
        const auto right = static_cast<short>(view_width);
        if (colour)
            CopyColourToWindow(top, 0, bottom, right);
        else
            CopyToWindow(top, 0, bottom, right);
    }

    void CopyToWindow(short top, short left, short bottom, short right)
    {
        GrafPtr saved;
        GetPort(&saved);
        SetPort(window);
        Rect box;
        SetRect(&box, left, top, right, bottom);
        CopyBits(&mono, &window->portBits, &box, &box, srcCopy, nullptr);
        SetPort(saved);
    }
};

void InitToolbox()
{
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(nullptr);
    InitCursor();
    FlushEvents(everyEvent, 0);
    // Key-up events are off by default; the game reads key releases. (SetEventMask is this low-memory global's
    // setter; Retro68's interfaces declare it without its glue.)
    LMSetSysEvtMask(everyEvent);
}

namespace {
#if defined(VERITY_TRACE)
// Test runs (VERITY_TRACE, off in a player's build): every line goes to "verity-trace.txt" beside the application,
// each with its TickCount, and to a window of its own where the screen has room for it beside the game's window:
// across the top until the game's window opens, then under that window (MacHost::MacHost). A screen with no room
// under the game (the SE's 512 x 342) closes the window then: nothing is ever drawn over the game. (Drawn on the
// Window Manager's port instead, the lines were painted over by the Finder's window and desktop updates.)
constexpr int kTraceRows = 8;
constexpr int kTraceLineHeight = 11;
constexpr int kTraceHeight = kTraceRows * kTraceLineHeight + 2;
int g_trace_line = 0;
WindowPtr g_trace_window = nullptr;
bool g_trace_on_screen = true;
short g_trace_top = -1; // under the game's window, once it is placed
std::FILE* g_trace_file = nullptr;

void TraceToFile(const std::string& line)
{
    static bool opened = false;
    if (!opened) {
        opened = true; // in the application's folder: the first line comes before the data folder is entered
        g_trace_file = std::fopen("verity-trace.txt", "a");
    }
    if (g_trace_file) {
        std::fprintf(g_trace_file, "%lu %s\n", static_cast<unsigned long>(TickCount()), line.c_str());
        std::fflush(g_trace_file);
        FlushVol(nullptr, 0); // onto the disk, so a run that ends in a crash still leaves its last lines
    }
}
#endif
} // namespace

namespace {
// The line's notice (ShowLineNotice): its text, and the tick it goes away.
constexpr short kNoticeInset = 4;
constexpr short kNoticeHeight = 16;
std::string g_notice;
unsigned long g_notice_at = 0;
unsigned long g_notice_duration = 0;
bool g_notice_changed = false;
FileProgress g_progress;

void SetNotice(const std::string& text, unsigned seconds)
{
    g_notice = text;
    g_notice_at = TickCount();
    g_notice_duration = seconds * 60UL;
    g_notice_changed = true;
#if defined(VERITY_TRACE)
    if (!text.empty())
        Trace("notice: " + text);
#endif
}

} // namespace

void ShowLineNotice(const std::string& text, unsigned seconds)
{
    g_progress = {};
    SetNotice(text, seconds);
}

void ShowFileProgress(std::string_view buffer, int frame_length)
{
    if (!g_progress.Update(buffer, frame_length, TickCount()))
        return;
    SetNotice("Progress: " + std::to_string(g_progress.received) + "/" + std::to_string(g_progress.total) + " bytes",
              g_progress.received == g_progress.total ? 1 : 0);
}

void ClearFileProgress()
{
    if (g_progress.total)
        ShowLineNotice({});
}

void ScriptNoteData()
{
#if defined(VERITY_TRACE)
    ++g_script_data;
    g_script_data_tick = TickCount();
#endif
}

void Trace(const std::string& line)
{
#if defined(VERITY_TRACE)
    TraceToFile(line);
    if (!g_trace_on_screen)
        return;
    // A line under the last, wrapping.
    GrafPtr saved;
    GetPort(&saved);
    if (!g_trace_window) {
        Rect bounds;
        const short trace_top = g_trace_top >= 0 ? g_trace_top : static_cast<short>(GetMBarHeight() + 1);
        SetRect(&bounds, 0, trace_top, qd.screenBits.bounds.right, static_cast<short>(trace_top + kTraceHeight));
        g_trace_window = NewWindow(nullptr, &bounds, reinterpret_cast<ConstStringPtr>("\p"), true, plainDBox,
                                   reinterpret_cast<WindowPtr>(-1L), false, 0);
    }
    if (!g_trace_window)
        return;
    SetPort(g_trace_window);
    TextFont(4); // Monaco
    TextSize(9);
    static std::string lines[kTraceRows];
    lines[g_trace_line] = line.substr(0, 170);
    g_trace_line = (g_trace_line + 1) % kTraceRows;
    lines[g_trace_line].clear(); // the gap under the newest line
    EraseRect(&g_trace_window->portRect);
    for (int row = 0; row < kTraceRows; ++row) {
        MoveTo(2, static_cast<short>(kTraceLineHeight * row + 9));
        DrawText(const_cast<char*>(lines[row].data()), 0, static_cast<short>(lines[row].size()));
    }
    SetPort(saved);
#else
    (void)line;
#endif
}

namespace {
// The menu bar's height while the game hides it (the compact Macs' layout), 0 when it is shown.
short g_hidden_menu_bar = 0;

// What the program changed of the System's state, given back: the menu bar (its height and its strip of the desktop)
// and the event mask without key-up events. At the host's end, and at an early stop (StopWithAlert).
void RestoreSystemState()
{
    if (g_hidden_menu_bar > 0) {
        LMSetMBarHeight(g_hidden_menu_bar);
        Rect bar = qd.screenBits.bounds;
        bar.bottom = static_cast<short>(bar.top + g_hidden_menu_bar);
        RgnHandle strip = NewRgn();
        RectRgn(strip, &bar);
        DiffRgn(GetGrayRgn(), strip, GetGrayRgn());
        DisposeRgn(strip);
        g_hidden_menu_bar = 0;
        DrawMenuBar();
    }
    LMSetSysEvtMask(static_cast<short>(static_cast<int>(everyEvent) - static_cast<int>(keyUpMask)));
}
} // namespace

MacHost::MacHost(const Options& options) : impl_(new Impl), options_(options)
{
    constexpr int kFrameWidth = 640;
    constexpr int kFrameHeight = 480;
    // Colour: 32-Bit QuickDraw (version 2.0 or later: direct pixel maps) and a main screen deeper than 1 bit. A Mac
    // whose System has no Gestalt (before 6.0.4) has neither (MacSystem.cpp): never call it there.
    const bool direct_pixels = System().quickdraw_version >= 0x0200;
    if (direct_pixels) {
        GDHandle screen = GetMainDevice();
        impl_->colour = screen && (**(**screen).gdPMap).pixelSize > 1;
    }
    Rect bounds = qd.screenBits.bounds;
    // A screen that can't show the whole frame below the menu bar (a 640 x 480 screen, such as an iMac's or a
    // Macintosh II's 13-inch one, or the compact Macs' 512 x 342) is the game's alone: the menu bar is hidden (its
    // height 0 and its strip part of the desktop's region, given back in ~MacHost) and the window starts at the top
    // of the screen. Below the bar, a 640 x 480 screen showed the frame's top 460 rows: the chat bar and the status
    // line were cut off. A 1-bit screen smaller than the frame also has the frame laid out in pieces over the whole
    // screen (classic/ScreenLayout.h).
    const int full_width = bounds.right - bounds.left;
    const int full_height = bounds.bottom - bounds.top;
    impl_->layout = !impl_->colour && (full_width < kFrameWidth || full_height < kFrameHeight);
    if (full_width < kFrameWidth || full_height - GetMBarHeight() < kFrameHeight) {
        g_hidden_menu_bar = LMGetMBarHeight();
        Rect bar = bounds;
        bar.bottom = static_cast<short>(bar.top + g_hidden_menu_bar);
        RgnHandle strip = NewRgn();
        RectRgn(strip, &bar);
        UnionRgn(GetGrayRgn(), strip, GetGrayRgn());
        DisposeRgn(strip);
        LMSetMBarHeight(0);
    }
    // A stop before the destructor runs (MacSystem.h, StopWithAlert) gives the menu bar and the key-up events back.
    SetStopCleanup(&RestoreSystemState);
    bounds.top += GetMBarHeight();
    const int screen_width = bounds.right - bounds.left;
    const int screen_height = bounds.bottom - bounds.top;
    // The frame's size where the screen holds it (640 x 480 and larger Macs), else the whole screen (below the menu
    // bar where there is one).
    impl_->view_width = std::min(screen_width, kFrameWidth);
    impl_->view_height = std::min(screen_height, kFrameHeight);
    Rect window_bounds;
    const short left = static_cast<short>(bounds.left + (screen_width - impl_->view_width) / 2);
#if defined(VERITY_TRACE)
    // Test runs: where the screen has room for the trace's window under the game's, the game's window goes to the
    // top (under the menu bar) and the trace's under it, neither covering the other; else the game's is centred, as
    // in a player's build, and the trace goes to its file only.
    const bool trace_fits = screen_height >= impl_->view_height + kTraceHeight + 4;
    const short top = static_cast<short>(trace_fits ? bounds.top + 1
                                                    : bounds.top + (screen_height - impl_->view_height) / 2);
    if (trace_fits) {
        g_trace_top = static_cast<short>(top + impl_->view_height + 3);
        if (g_trace_window)
            MoveWindow(g_trace_window, 0, g_trace_top, false);
    } else {
        if (g_trace_window)
            DisposeWindow(g_trace_window);
        g_trace_window = nullptr;
        g_trace_on_screen = false;
    }
#else
    const short top = static_cast<short>(bounds.top + (screen_height - impl_->view_height) / 2);
#endif
    SetRect(&window_bounds, left, top, static_cast<short>(left + impl_->view_width),
            static_cast<short>(top + impl_->view_height));
    const auto title = reinterpret_cast<ConstStringPtr>("\pEndless Online");
    const auto in_front = reinterpret_cast<WindowPtr>(-1L);
    impl_->window = direct_pixels ? NewCWindow(nullptr, &window_bounds, title, true, plainDBox, in_front, false, 0)
                                  : NewWindow(nullptr, &window_bounds, title, true, plainDBox, in_front, false, 0);
    if (!impl_->window) {
        error_ = "no window";
        return;
    }
    SetPort(impl_->window);
    if (impl_->colour) {
        impl_->colour_bits.assign(static_cast<std::size_t>(impl_->view_width) * impl_->view_height, 0x7FFF);
        PixMap& map = impl_->colour_map;
        map.baseAddr = reinterpret_cast<Ptr>(impl_->colour_bits.data());
        map.rowBytes = static_cast<short>((impl_->view_width * 2) | 0x8000); // the top bit: a pixel map
        SetRect(&map.bounds, 0, 0, static_cast<short>(impl_->view_width), static_cast<short>(impl_->view_height));
        map.hRes = map.vRes = 72L << 16;
        map.pixelType = RGBDirect;
        map.pixelSize = 16;
        map.cmpCount = 3;
        map.cmpSize = 5;
        // A direct map's colour table is not used, but CopyBits expects one: the screen's.
        map.pmTable = (**(**GetMainDevice()).gdPMap).pmTable;
    }
    Trace(impl_->colour ? "host: colour window" : "host: 1-bit window");

    const short row_bytes = static_cast<short>((impl_->view_width + 15) / 16 * 2);
    impl_->mono_bits.assign(static_cast<std::size_t>(row_bytes) * impl_->view_height, 0);
    impl_->mono.baseAddr = reinterpret_cast<Ptr>(impl_->mono_bits.data());
    impl_->mono.rowBytes = row_bytes;
    SetRect(&impl_->mono.bounds, 0, 0, static_cast<short>(impl_->view_width), static_cast<short>(impl_->view_height));
    // A frame the size of the screen's viewport starts at the frame's centre column, top row: the game view.
    impl_->origin_x = (kFrameWidth - impl_->view_width) / 2;
    impl_->origin_y = 0;
    impl_->start_ticks = TickCount();
    ok_ = true;
#if defined(VERITY_TRACE) && !defined(__powerpc__) && !defined(__ppc__)
    StartProfile();
#endif
}

MacHost::~MacHost()
{
    if (const short error = mac_tcp_shutdown()) {
#if defined(VERITY_TRACE)
        Trace("MacTCP: release not completed at quit (" + std::to_string(error) + ")");
#else
        ShowMessage("MacTCP", "The driver did not finish closing the connection.");
#endif
    }
    SetStopCleanup(nullptr);
    if (impl_->window)
        DisposeWindow(impl_->window);
    RestoreSystemState();
    delete impl_;
}

void MacHost::SetViewportOrigin(int x, int y)
{
    impl_->origin_x = x;
    impl_->origin_y = y;
    impl_->copy_all = true;
    impl_->remap_mouse = true;
}

std::uint64_t MacHost::NowMs()
{
    return TicksToMs(static_cast<std::uint32_t>(TickCount() - impl_->start_ticks));
}

#if defined(VERITY_MAC_AUDIO)
void MacHost::PumpAudio()
{
    impl_->audio.Pump();
}
#endif

void MacHost::Sleep(std::uint32_t ms)
{
    const std::uint64_t until = NowMs() + ms;
    while (NowMs() < until) {
#if defined(VERITY_MAC_AUDIO)
        PumpAudio();
#endif
        SystemTask();
    }
}

std::vector<host::Event> MacHost::PollEvents()
{
    std::vector<host::Event> events;
    SystemTask();
    if (::classic::LowResource())
        mac_tcp_prefetch();
#if defined(VERITY_MAC_AUDIO)
    PumpAudio();
    if (const short error = impl_->audio.TakeError())
        ShowMessage("Audio unavailable", "The Sound Manager returned error " + std::to_string(error) + ".");
#endif

#if defined(VERITY_MONO_SURFACES)
    // The small-memory build, twice a second in play (GameMemory.cpp; here no game code is on the stack):
    // - under 200 KB free (a window to open, a map's crowd), the map graphics least recently drawn are freed, the
    //   oldest first (not drawn for 8 age passes, then 4, 2, 1), until 200 KB is free again. A graphic the last pass
    //   drew (the screen, and the game's draw range round it) is never let go, so nothing shown turns black;
    // - a cushion of 48 KB is kept aside; a request the heap cannot meet (a window opening while the map's graphics
    //   fill the heap) lets it go and is met from it, and the next poll frees the same way and makes the cushion
    //   again as soon as one block of 56 KB is free. Without it the SE stopped out of memory opening the quest dialog
    //   on a busy map;
    // - only if that leaves no room for the cushion, at most once in 10 seconds, the map's graphics are let go as at a
    //   change of map, all but the ground's tiles first: the map loads back what it shows over a few frames. The
    //   tiles go too only if that is still not room enough; let go, walking into ground not yet loaded back showed
    //   black diamonds for seconds, where the objects and walls come back unseen.
    static unsigned long memory_checked_at = 0;
    static unsigned long graphics_released_at = 0;
    constexpr long kLowMemory = 200L * 1024;
    constexpr long kCushion = 48L * 1024; // over the largest single request seen in play (40 KB, in a fight)
    constexpr long kCushionSlack = 8L * 1024;
    static bool cushion_set = false;
    if (!cushion_set) {
        cushion_set = true;
        g_cushion = NewPtr(kCushion);
        g_next_new_handler = std::set_new_handler(LetCushionGo);
    }
    const auto free_idle = [](long target) {
        const long before = FreeMem();
        int freed = 0;
        for (const int idle : {8, 4, 2, 1}) {
            if (FreeMem() >= target)
                break;
            freed += PurgeIdleGraphics(idle);
        }
#if defined(VERITY_TRACE)
        if (freed)
            Trace("memory: " + std::to_string(freed) + " graphics least recently drawn freed, " +
                  std::to_string(before / 1024) + " -> " + std::to_string(FreeMem() / 1024) + " KB");
#else
        (void)before;
#endif
        return freed;
    };
    static unsigned long cushion_released_at = 0;
    if (!g_cushion && TickCount() - cushion_released_at >= 15) {
        // The cushion went to a request: room now, before the next one.
        cushion_released_at = TickCount();
        free_idle(kLowMemory);
        // Made again once one block of its size and a little more is free (MaxBlock: after the heap is compacted).
        const auto remake = [] {
            if (MaxBlock() >= kCushion + kCushionSlack)
                g_cushion = NewPtr(kCushion);
            return g_cushion != nullptr;
        };
        if (!remake() && (graphics_released_at == 0 || TickCount() - graphics_released_at >= 600) &&
            ReleaseMapGraphics(false)) {
            graphics_released_at = TickCount();
#if defined(VERITY_TRACE)
            Trace("memory: no room for the cushion; the map's graphics but the ground let go");
#endif
            if (!remake() && ReleaseMapGraphics(true)) {
#if defined(VERITY_TRACE)
                Trace("memory: still no room; the ground's tiles let go too");
#endif
                remake();
            }
#if defined(VERITY_TRACE)
            TraceMemory();
#endif
        }
#if defined(VERITY_TRACE)
        if (g_cushion)
            Trace("memory: the cushion made again");
#endif
    }
    if (TickCount() - memory_checked_at >= 30) {
        memory_checked_at = TickCount();
        if (FreeMem() < kLowMemory)
            free_idle(kLowMemory);
    }
#endif
#if defined(VERITY_MONO_SURFACES) && defined(VERITY_UNLOAD_SEGMENTS)
    // The small-memory build: every two seconds, the code segments Segments.cpp may unload, when not running, become
    // purgeable (here no game code is on the stack).
    static unsigned long segments_unloaded_at = 0;
    if (TickCount() - segments_unloaded_at >= 120) {
        segments_unloaded_at = TickCount();
        UnloadPhaseSegments();
    }
#endif
#if defined(VERITY_MONO_SURFACES) && defined(VERITY_TRACE)
    // Test runs: every 30 seconds, a few times, what keeps an address in the segments that may be unloaded.
    static unsigned long pointers_traced_at = 0;
    static int pointer_traces = 0;
    if (pointer_traces < 8 && TickCount() - pointers_traced_at >= 1800) {
        pointers_traced_at = TickCount();
        ++pointer_traces;
        TraceSegmentPointers();
    }
#endif
    const std::uint64_t now = NowMs();
    if (options_.exit_after_ms > 0 && now >= options_.exit_after_ms && !impl_->exit_sent) {
        impl_->exit_sent = true;
        host::Event close;
        close.type = host::EventType::kCloseRequested;
        close.time_ms = now;
        events.push_back(close);
    }

    auto modifiers_changed = [&](short modifiers, std::uint64_t time_ms) {
        for (const Modifier& modifier : kModifiers) {
            const bool was = (impl_->modifiers & modifier.mask) != 0;
            const bool is = (modifiers & modifier.mask) != 0;
            if (was == is)
                continue;
            host::Event key;
            key.type = is ? host::EventType::kKeyDown : host::EventType::kKeyUp;
            key.virtual_key = modifier.virtual_key;
            key.scan_code = modifier.scan_code;
            key.shift = ShiftBits(modifiers);
            key.time_ms = time_ms;
            events.push_back(key);
        }
        impl_->modifiers = modifiers;
    };

    GrafPtr saved;
    GetPort(&saved);
    SetPort(impl_->window);
    EventRecord event{};
    while (GetNextEvent(everyEvent, &event)) {
        const std::uint64_t time_ms = TicksToMs(static_cast<std::uint32_t>(event.when - impl_->start_ticks));
        if (!impl_->suspended)
            modifiers_changed(event.modifiers, time_ms);
        switch (event.what) {
        case keyDown:
        case autoKey:
        case keyUp: {
            const int code = static_cast<int>((event.message & keyCodeMask) >> 8);
            if (event.what == keyDown && (event.modifiers & cmdKey) && (event.message & charCodeMask) == 'q') {
                host::Event close;
                close.type = host::EventType::kCloseRequested;
                close.time_ms = time_ms;
                events.push_back(close);
                break;
            }
            const KeyCodes keys = KeyFromMac(code);
            if (keys.virtual_key == 0 && keys.scan_code == 0)
                break;
            host::Event key;
            key.type = event.what == keyUp ? host::EventType::kKeyUp : host::EventType::kKeyDown;
            key.virtual_key = keys.virtual_key;
            key.scan_code = keys.scan_code;
            key.shift = ShiftBits(event.modifiers);
            key.time_ms = time_ms;
            key.repeat = event.what == autoKey;
            events.push_back(key);
            break;
        }
        case mouseDown:
        case mouseUp: {
            WindowPtr hit = nullptr;
            // A press in the game's own window only (not the menu bar, the desktop, or a test run's trace window).
            if (event.what == mouseDown && (FindWindow(event.where, &hit) != inContent || hit != impl_->window))
                break;
            Point where = event.where;
            GlobalToLocal(&where);
            host::Event click;
            click.type = event.what == mouseDown ? host::EventType::kMouseDown : host::EventType::kMouseUp;
            // One button: Control-click or Command-click is the right button, as on every Mac since.
            click.button = (event.modifiers & kControlMask) ? 1 : 0;
            impl_->ScreenToFrame(where.h, where.v, &click.x, &click.y);
            click.shift = ShiftBits(event.modifiers) | (click.button ? host::kShiftRight : host::kShiftLeft);
            click.time_ms = time_ms;
            if (event.what == mouseUp && !impl_->mouse_down)
                break;
            impl_->mouse_down = event.what == mouseDown;
            events.push_back(click);
            break;
        }
        case updateEvt:
            if (reinterpret_cast<WindowPtr>(event.message) == impl_->window) {
                BeginUpdate(impl_->window);
                impl_->Redraw();
                DrawLineNotice();
                EndUpdate(impl_->window);
            } else {
                // Any other window of ours (the test runs' trace): its update is taken, or it comes back forever.
                const auto other = reinterpret_cast<WindowPtr>(event.message);
                BeginUpdate(other);
                EndUpdate(other);
            }
            break;
        case osEvt: {
            // MultiFinder's suspend and resume (the message's low bit: resuming).
            const unsigned kind = static_cast<unsigned>(event.message >> 24) & 0xFFU;
            if (kind == 1 /* suspendResumeMessage */) {
                impl_->suspended = !(event.message & 1);
                if (impl_->suspended)
                    impl_->modifiers = 0;
                host::Event focus;
                focus.type = (event.message & 1) ? host::EventType::kFocusGained : host::EventType::kFocusLost;
                focus.time_ms = time_ms;
                events.push_back(focus);
            }
            break;
        }
        default:
            break;
        }
    }
    // A modifier pressed alone posts no keyDown or keyUp. Sample even when the queue was empty.
    if (!impl_->suspended) {
        short modifiers = event.modifiers;
#if defined(__powerpc__) || defined(__ppc__)
        std::uint8_t keys[16]{};
        GetKeys(keys);
        const auto held = [&](unsigned code) { return (keys[code >> 3] & (1U << (code & 7))) != 0; };
        if (held(0x3B) || held(0x3E)) // left and right Control on an extended keyboard
            modifiers |= ControlKey;
        if (held(0x37) || held(0x36))
            modifiers |= cmdKey;
#endif
        modifiers_changed(modifiers, NowMs());
    }
#if defined(VERITY_TRACE)
    // Test runs: the script's steps that are due (LoadScript).
    if (!g_script_loaded)
        LoadScript();
    // One event per poll, and a step the game was too busy to take on time moves the rest back by as much: on a slow
    // machine one long frame (a face or a screen being read) would otherwise deliver a login's keys, Tab and click
    // all at once.
    static std::uint64_t script_lag = 0;
    static bool waiting = false;
    static std::uint64_t wait_began = 0;
    static unsigned long wait_data = 0;
    static std::uint32_t wait_sum = 0;
    // An attack or walk step's keys and click parts still to send (one a pass), when it looks again (and how long
    // after its last part has gone), the map it began on, the clicks or strikes it has made.
    static std::vector<host::Event> pursue_sends;
    static std::size_t pursue_sent = 0;
    static bool pursue_done = false; // one of them has died, or the player is there: the step ends once all have gone
    static std::uint64_t pursue_look = 0;
    static std::uint64_t pursue_settle = 0;
    static int pursue_map = 0;
    static int pursue_clicks = 0;
    while (g_script_next < g_script.size() && g_script[g_script_next].at_ms + script_lag <= now) {
        const ScriptStep& next = g_script[g_script_next];
        if (next.wait != ScriptWait::kNone) {
            if (!waiting) {
                waiting = true;
                wait_began = now;
                wait_data = g_script_data;
                wait_sum = g_script_frame_sum;
                int tile_x = 0;
                int tile_y = 0;
                if (next.wait == ScriptWait::kPursue && !ScriptPlayerAt(&pursue_map, &tile_x, &tile_y))
                    pursue_map = 0;
            }
            const std::uint64_t quiet_since =
                std::max<std::uint64_t>(wait_began, TicksToMs(static_cast<std::uint32_t>(
                                                        g_script_data_tick - impl_->start_ticks)));
            bool done = false;
            switch (next.wait) {
            case ScriptWait::kFrame:
                done = frames_presented_ > 0;
                break;
            case ScriptWait::kChange:
                done = g_script_frame_sum != wait_sum;
                break;
            case ScriptWait::kData:
                done = g_script_data != wait_data;
                break;
            case ScriptWait::kStill: {
                const std::uint64_t still_since = std::max<std::uint64_t>(
                    wait_began, TicksToMs(static_cast<std::uint32_t>(g_script_frame_tick - impl_->start_ticks)));
                done = now >= still_since + next.quiet_ms;
                break;
            }
            case ScriptWait::kQuiet:
                done = g_script_data_tick != 0 && now >= quiet_since + next.quiet_ms;
                break;
            case ScriptWait::kGame:
                done = ScriptStateIs(static_cast<ScriptState>(next.state), next.state_arg);
                break;
            case ScriptWait::kCursor:
                done = ScriptCursorAt(g_script_mouse_x, g_script_mouse_y);
                break;
            case ScriptWait::kPursue: {
                if (pursue_done) {
                    done = true;
                    break;
                }
                if (pursue_sent < pursue_sends.size() || now < pursue_look)
                    break;
                pursue_sends.clear();
                pursue_sent = 0;
                const bool attack = next.target < 0;
                int x = 0;
                int y = 0;
                const ScriptPursuit what =
                    attack ? ScriptAttack(next.state_arg, &x, &y)
                           : ScriptWalk(static_cast<ScriptTarget>(next.target), next.target_npc, next.target_y,
                                        pursue_map, &x, &y);
                // The trace: each change of what it does (a walk to a new point, or from a new tile, counts as one).
                int map = 0;
                int tile_x = 0;
                int tile_y = 0;
                ScriptPlayerAt(&map, &tile_x, &tile_y);
                static ScriptPursuit traced = ScriptPursuit::kWait;
                static int traced_x = -1;
                static int traced_y = -1;
                static int traced_tile = -1;
                const int tile = tile_x * 1000 + tile_y;
                if (what != ScriptPursuit::kWait && (attack || what != ScriptPursuit::kDone) &&
                    (what != traced ||
                     (what == ScriptPursuit::kWalk && (x != traced_x || y != traced_y || tile != traced_tile)))) {
                    Trace(std::string("script: ") + (attack ? "attack: " : "walk: ") +
                          (what == ScriptPursuit::kStrike ? "strike"
                           : what == ScriptPursuit::kTurn ? "turn"
                           : what == ScriptPursuit::kWalk ? "to " + std::to_string(x) + "," + std::to_string(y) +
                                                                " from " + std::to_string(tile_x) + "," +
                                                                std::to_string(tile_y)
                           : what == ScriptPursuit::kNoWay ? "no way there from " + std::to_string(tile_x) + "," +
                                                                 std::to_string(tile_y)
                           : what == ScriptPursuit::kDismiss ? std::string("an npc's dialog opened: Cancel")
                                                             : "one died"));
                    traced = what;
                    traced_x = x;
                    traced_y = y;
                    traced_tile = tile;
                }
                pursue_settle = 100;
                if (what == ScriptPursuit::kDone || what == ScriptPursuit::kNoWay) {
                    pursue_done = true;
                    done = true;
                    traced = ScriptPursuit::kWait; // the next step's first walk is traced
                } else if (what == ScriptPursuit::kStrike) {
                    // A tap of Ctrl, one strike. The game takes an attack only half a second after its last try
                    // (GameController::IsActionDelayElapsed, which Sys_keyboard asks on every pass while Ctrl is
                    // down), so a held Ctrl strikes once where the passes come faster than that; a tap, then a look
                    // again after more than that, strikes each time at any speed, as a player tapping it does.
                    pursue_sends.push_back(ScriptKey(0x11, true));
                    pursue_sends.push_back(ScriptKey(0x11, false));
                    pursue_settle = 550;
                    ++pursue_clicks;
                } else if (what == ScriptPursuit::kTurn) {
                    pursue_sends.push_back(ScriptKey(x, true));
                    pursue_sends.push_back(ScriptKey(x, false));
                    pursue_settle = 300;
                } else if (what == ScriptPursuit::kWalk || what == ScriptPursuit::kDismiss) {
                    // Pressed, then a look again once the game has had time to take it on: a walk under way waits, a
                    // click it did not take (or a walk an npc stopped) is made again from where the player is.
                    host::Event mouse;
                    mouse.x = x;
                    mouse.y = y;
                    mouse.type = host::EventType::kMouseMove;
                    pursue_sends.push_back(mouse);
                    mouse.type = host::EventType::kMouseDown;
                    mouse.shift = host::kShiftLeft;
                    pursue_sends.push_back(mouse);
                    mouse.type = host::EventType::kMouseUp;
                    mouse.shift = 0;
                    pursue_sends.push_back(mouse);
                    pursue_settle = 600;
                    ++pursue_clicks;
                }
                pursue_look = now + pursue_settle;
                break;
            }
            default:
                done = true;
            }
            bool timed_out = !done && next.max_ms != 0 && now >= wait_began + next.max_ms;
            if (next.wait == ScriptWait::kPursue && pursue_sent < pursue_sends.size()) {
                // The step's next key or click part; the step goes on until they have all gone. A walk's button waits
                // for the game's cursor tile under the point, as a map click's does (half a second at most).
                static std::uint64_t moved_at = 0;
                host::Event event = pursue_sends[pursue_sent];
                if (event.type == host::EventType::kMouseDown && !ScriptCursorAt(event.x, event.y) &&
                    now < moved_at + 500)
                    break;
                ++pursue_sent;
                if (event.type == host::EventType::kMouseMove)
                    moved_at = now;
                if (pursue_sent == pursue_sends.size())
                    pursue_look = now + pursue_settle;
                event.time_ms = now;
                events.push_back(event);
                break;
            }
            if (next.wait == ScriptWait::kPursue && !done && !timed_out)
                break;
            const int clicks = pursue_clicks;
            if (next.wait == ScriptWait::kPursue) {
                pursue_sends.clear();
                pursue_sent = 0;
                pursue_done = false;
                pursue_clicks = 0;
            }
            if (!done && !timed_out)
                break;
            if (next.wait != ScriptWait::kCursor || timed_out) // a map click's own wait only when it fails
                Trace("script: " + next.text + (timed_out ? ": timed out after " : ": after ") +
                      std::to_string(now - wait_began) + " ms" +
                      (next.wait != ScriptWait::kPursue ? std::string()
                       : next.target >= 0 ? ", " + std::to_string(clicks) + (clicks == 1 ? " click" : " clicks")
                                          : ", " + std::to_string(clicks) + (clicks == 1 ? " strike" : " strikes")));
            waiting = false;
            ++g_script_next;
            script_lag = now - next.at_ms;
            continue;
        }
        const ScriptStep& due = g_script[g_script_next++];
        script_lag = now - due.at_ms;
        if (due.memory) {
            TraceMemory();
#if !defined(__powerpc__) && !defined(__ppc__)
            TraceHeapBlocks();
#endif
            continue;
        }
        if (due.pointer != kPointerNone) {
            if (due.pointer == kPointerMove)
                MovePointerTo(impl_->window, due.event.x, due.event.y);
            else
                PostButton(due.pointer == kPointerDown);
            Trace("script: " + due.text);
            continue;
        }
        host::Event step = due.event;
        if (due.target >= 0) {
            // Found now, where the npc is: the point (or arrow) for this step and the ones after it that share it.
            static bool found = false;
            static int found_x = 0;
            static int found_y = 0;
            if (due.locate) {
                const ScriptTarget target = static_cast<ScriptTarget>(due.target);
                found = target == ScriptTarget::kTile
                            ? ScriptLocateTile(target, due.target_npc, due.target_y, &found_x, &found_y)
                            : ScriptLocate(target, due.target_npc, &found_x, &found_y);
                Trace("script: " + due.text +
                      (found ? ": at " + std::to_string(found_x) + "," + std::to_string(found_y) : ": not found"));
            }
            if (!found)
                continue;
            if (static_cast<ScriptTarget>(due.target) == ScriptTarget::kTowardNpc) {
                const int code = MacCodeForVirtualKey(found_x);
                if (code < 0)
                    continue;
                const KeyCodes keys = KeyFromMac(code);
                step.virtual_key = keys.virtual_key;
                step.scan_code = keys.scan_code;
            } else {
                step.x = found_x;
                step.y = found_y;
            }
        }
        if (step.type == host::EventType::kMouseMove) {
            g_script_mouse_x = step.x;
            g_script_mouse_y = step.y;
        }
        step.time_ms = now;
        events.push_back(step);
        // A typed key's release goes with its press: one poll later (a frame, half a second on a busy map on the SE)
        // the game's ticks would have seen the key held that long and repeated it ("hhhhheeee"). The key pacing
        // (KeyPacing.h) still lets one tick see it down.
        if (step.type == host::EventType::kKeyDown && g_script_next < g_script.size()) {
            const ScriptStep& release = g_script[g_script_next];
            // Only a tap (a typed key, held 60 ms); a key held on purpose ("key NAME HELD") keeps its own time.
            if (release.event.type == host::EventType::kKeyUp && release.event.scan_code == step.scan_code &&
                release.target < 0 && !release.memory && release.at_ms - due.at_ms <= 100) {
                host::Event up = release.event;
                up.time_ms = now;
                events.push_back(up);
                ++g_script_next;
            }
        }
        break;
    }
#endif
    Point mouse;
    GetMouse(&mouse);
    if (impl_->remap_mouse || mouse.h != impl_->mouse.h || mouse.v != impl_->mouse.v) {
        impl_->remap_mouse = false;
        impl_->mouse = mouse;
        host::Event move;
        impl_->ScreenToFrame(mouse.h, mouse.v, &move.x, &move.y);
        if (move.x != impl_->frame_mouse.h || move.y != impl_->frame_mouse.v) {
            impl_->frame_mouse.h = static_cast<short>(move.x);
            impl_->frame_mouse.v = static_cast<short>(move.y);
            move.type = host::EventType::kMouseMove;
            move.shift = ShiftBits(impl_->modifiers) | (impl_->mouse_down ? host::kShiftLeft : 0U);
            move.time_ms = now;
            events.push_back(move);
        }
    }
    SetPort(saved);
    if (!g_notice.empty() && g_notice_duration != 0 && TickCount() - g_notice_at >= g_notice_duration)
        ShowLineNotice({});
    if (g_notice_changed) {
        g_notice_changed = false;
        impl_->Redraw(static_cast<short>(impl_->view_height - kNoticeInset - kNoticeHeight));
        DrawLineNotice();
    }
    return events;
}

void MacHost::DrawLineNotice()
{
    Impl& v = *impl_;
    if (g_notice.empty() || v.window == nullptr)
        return;
    GrafPtr saved;
    GetPort(&saved);
    SetPort(v.window);
    PenNormal();
    ForeColor(blackColor);
    BackColor(whiteColor);
    TextMode(srcOr);
    TextFace(0);
    TextFont(4); // Monaco
    TextSize(9);
    const short length = static_cast<short>(g_notice.size());
    const short width = static_cast<short>(TextWidth(const_cast<char*>(g_notice.data()), 0, length) + 10);
    const short bottom = static_cast<short>(v.view_height - kNoticeInset);
    Rect box;
    SetRect(&box, kNoticeInset, static_cast<short>(bottom - kNoticeHeight), static_cast<short>(kNoticeInset + width),
            bottom);
    EraseRect(&box);
    FrameRect(&box);
    MoveTo(9, static_cast<short>(bottom - 5));
    DrawText(const_cast<char*>(g_notice.data()), 0, length);
    SetPort(saved);
}

void MacHost::Present(const gfx::PixelBuffer& frame, const gfx::Rect& area)
{
    if (::classic::LowResource())
        mac_tcp_prefetch();
#if defined(VERITY_MAC_AUDIO)
    PumpAudio();
#endif
    const std::uint32_t started = TickCount();
    ++frames_presented_;
    const auto draw_notice = [this] { DrawLineNotice(); };
    struct AfterPresent {
        const decltype(draw_notice)& draw;
        ~AfterPresent() { draw(); }
    } after_present{draw_notice};
#if defined(VERITY_TRACE)
    if (frames_presented_ == 1 || frames_presented_ == 10 || frames_presented_ % 1000 == 0)
        Trace("host: frame " + std::to_string(frames_presented_) + ", " + std::to_string(area.Width()) + " x " +
              std::to_string(area.Height()) + " of " + std::to_string(frame.width()) + " x " +
              std::to_string(frame.height()) + ", " + std::to_string(frame.format().bits_per_pixel) + "-bit" +
              (frame.mono() ? " mono" : ""));
    // The memory every 10 s of play: on a 4 MB SE, what a map's play takes shows up between two of them.
    static std::uint32_t next_memory = 0;
    // The drawing's pace over the same 10 s: frames presented, and the ticks Present itself took of them.
    static std::uint32_t paced_from = 0;
    static std::uint32_t paced_frames = 0;
    static std::uint32_t present_ticks = 0;
    present_ticks += static_cast<std::uint32_t>(last_present_ms_ * 60 / 1000);
    ++paced_frames;
    if (frames_presented_ == 1 || frames_presented_ == 10 || started >= next_memory) {
        if (paced_from && started > paced_from)
            Trace("draw: " + std::to_string(paced_frames) + " frames in " + std::to_string(started - paced_from) +
                  " ticks (" + std::to_string(paced_frames * 600 / (started - paced_from)) + " per 10 s), present " +
                  std::to_string(present_ticks * 100 / (started - paced_from)) + "% of the time");
        paced_from = started;
        paced_frames = 0;
        present_ticks = 0;
        TraceMemory();
#if !defined(__powerpc__) && !defined(__ppc__)
        if (frames_presented_ > 10)
            TraceHeapBlocks();
#endif
#if defined(VERITY_TRACE_NEW)
        if (frames_presented_ > 10)
            TraceLargeBlocks();
#endif
#if !defined(__powerpc__) && !defined(__ppc__)
        // In play: where the last 10 s went (the sampling profile, restarted for the next 10 s).
        if (frames_presented_ > 10 && ScreenPhaseNow() == ScreenPhase::kGame) {
            TraceProfile();
#if defined(VERITY_TRACE)
            const std::string slow = verity::gfx::TakeSlowCopies();
            if (!slow.empty())
                Trace("slow copies:" + slow);
#endif
            g_profile_count = 0;
            g_profile_ticks = 0;
            StartProfile();
        }
#endif
        next_memory = started + 600;
    }
#if !defined(__powerpc__) && !defined(__ppc__)
    if (frames_presented_ == 1)
        TraceProfile(); // where start-up spent its time
#endif
    {
        // A script's "wait change": a checksum of a 40 x 30 grid of the frame's pixels.
        std::uint32_t sum = 0;
        for (int y = 4; y < frame.height(); y += std::max(1, frame.height() / 30))
            for (int x = 4; x < frame.width(); x += std::max(1, frame.width() / 40))
                sum = sum * 31U + frame.Get(x, y);
        if (sum != g_script_frame_sum)
            g_script_frame_tick = TickCount();
        g_script_frame_sum = sum;
    }
#endif
    // Full screen and Low Resource Mode use 16-bit surfaces; normal windowed drawing uses XRGB32.
    const int depth = frame.format().bits_per_pixel;
    if (depth != 16 && depth != 32)
        return;
    if (depth == 16 && !frame.mono() && !impl_->colour && !(impl_->luminance_format == frame.format()))
        impl_->BuildLuminance(frame.format());

    Impl& v = *impl_;
    if (v.layout) {
        v.PresentPieces(frame, area);
        last_present_ms_ = static_cast<std::uint32_t>(TicksToMs(TickCount() - started));
        return;
    }
    const int origin_x = area.left + v.origin_x;
    const int origin_y = area.top + v.origin_y;
    const int left = std::max(area.left, origin_x);
    const int top = std::max(area.top, origin_y);
    const int right = std::min(area.right, origin_x + v.view_width);
    const int bottom = std::min(area.bottom, origin_y + v.view_height);
    if (v.colour && !frame.mono()) {
        if (left < right && top < bottom) {
            int first = bottom;
            int last = top;
            for (int y = top; y < bottom; ++y) {
                if (v.ConvertColourRow(frame, y, left, right, y - origin_y, left - origin_x) || v.copy_all) {
                    first = std::min(first, y);
                    last = y + 1;
                }
            }
            v.copy_all = false;
            if (first < last)
                v.CopyColourToWindow(static_cast<short>(first - origin_y), static_cast<short>(left - origin_x),
                                     static_cast<short>(last - origin_y), static_cast<short>(right - origin_x));
#if defined(VERITY_TRACE)
            if (frames_presented_ == 1)
                Trace("host: first colour copy, QDError " + std::to_string(QDError()));
#endif
        }
        last_present_ms_ = static_cast<std::uint32_t>(TicksToMs(TickCount() - started));
        return;
    }
    int changed_top = -1;
    int changed_bottom = -1;
    // Whole bytes of the mono bitmap: from the byte holding `left` to the one holding `right - 1`.
    const int x0 = origin_x + ((left - origin_x) & ~7);
    const int x1 = origin_x + ((right - origin_x + 7) & ~7);
    for (int y = top; y < bottom; ++y) {
        auto* row = v.mono_bits.data() + static_cast<std::size_t>(y - origin_y) * v.mono.rowBytes;
        if (v.ConvertRowTo(frame, y, x0, x1, row + (x0 - origin_x) / 8)) {
            if (changed_top < 0)
                changed_top = y;
            changed_bottom = y + 1;
        }
    }
    if (v.copy_all) {
        v.copy_all = false;
        v.CopyToWindow(0, 0, static_cast<short>(v.view_height), static_cast<short>(v.view_width));
    } else if (changed_top >= 0) {
        v.CopyToWindow(static_cast<short>(changed_top - origin_y), static_cast<short>(x0 - origin_x),
                       static_cast<short>(changed_bottom - origin_y), static_cast<short>(x1 - origin_x));
    }
    last_present_ms_ = static_cast<std::uint32_t>(TicksToMs(TickCount() - started));
}

std::string MacHost::ClipboardText()
{
    // The desk scrap as the Scrap Manager keeps it in memory (Inside Macintosh I-457): entries of type (4 bytes),
    // length (4) and data, padded to an even length. The interfaces Retro68 ships have no GetScrap; the scrap's
    // handle and size are low-memory globals. A scrap the system has written out to disk is not read.
    std::string result;
    const Handle scrap = LMGetScrapHandle();
    const long size = LMGetScrapSize();
    if (!scrap || !*scrap || size <= 0)
        return result;
    const unsigned char* bytes = reinterpret_cast<const unsigned char*>(*scrap);
    long at = 0;
    while (at + 8 <= size) {
        const std::uint32_t type = (std::uint32_t{bytes[at]} << 24) | (std::uint32_t{bytes[at + 1]} << 16) |
                                   (std::uint32_t{bytes[at + 2]} << 8) | bytes[at + 3];
        const long length = static_cast<long>((std::uint32_t{bytes[at + 4]} << 24) |
                                              (std::uint32_t{bytes[at + 5]} << 16) |
                                              (std::uint32_t{bytes[at + 6]} << 8) | bytes[at + 7]);
        at += 8;
        if (length < 0 || at + length > size)
            break;
        if (type == 'TEXT') {
            result.assign(reinterpret_cast<const char*>(bytes + at), static_cast<std::size_t>(length));
            break;
        }
        at += (length + 1) & ~1L;
    }
    // The game's text is Windows-1252; the Mac's is Mac Roman. ASCII is common to both.
    for (char& c : result)
        if (static_cast<unsigned char>(c) >= 0x80)
            c = '?';
    return result;
}

void MacHost::ShowMessage(const std::string& title, const std::string& text)
{
    AskMessage(title, text, {"OK"}, 0, 0);
}

int MacHost::AskMessage(const std::string& title, const std::string& text, const std::vector<std::string>& buttons,
                        int default_button, int cancel_button)
{
    // A box drawn on the window: the title, the text wrapped by TextEdit, the buttons along the bottom.
    GrafPtr saved;
    GetPort(&saved);
    SetPort(impl_->window);
    const short width = static_cast<short>(std::min(impl_->view_width - 20, 400));
    const short height = 150;
    Rect box;
    SetRect(&box, 0, 0, width, height);
    OffsetRect(&box, static_cast<short>((impl_->view_width - width) / 2),
               static_cast<short>((impl_->view_height - height) / 2));
    EraseRect(&box);
    FrameRect(&box);
    InsetRect(&box, 3, 3);
    FrameRect(&box);
    TextFont(0); // the system font
    TextSize(0);
    MoveTo(static_cast<short>(box.left + 10), static_cast<short>(box.top + 16));
    DrawText(const_cast<char*>(title.data()), 0, static_cast<short>(std::min<std::size_t>(title.size(), 255)));
    Rect text_box;
    SetRect(&text_box, static_cast<short>(box.left + 10), static_cast<short>(box.top + 24),
            static_cast<short>(box.right - 10), static_cast<short>(box.bottom - 34));
    TETextBox(const_cast<char*>(text.data()), static_cast<long>(text.size()), &text_box, teFlushDefault);
    std::vector<Rect> button_boxes;
    short right = static_cast<short>(box.right - 10);
    for (std::size_t i = buttons.size(); i-- > 0;) {
        Rect button;
        SetRect(&button, static_cast<short>(right - 70), static_cast<short>(box.bottom - 28), right,
                static_cast<short>(box.bottom - 8));
        FrameRoundRect(&button, 12, 12);
        if (static_cast<int>(i) == default_button) {
            Rect outline = button;
            InsetRect(&outline, -4, -4);
            PenSize(3, 3);
            FrameRoundRect(&outline, 16, 16);
            PenSize(1, 1);
        }
        const std::string& caption = buttons[i];
        const short caption_width = TextWidth(const_cast<char*>(caption.data()), 0, static_cast<short>(caption.size()));
        MoveTo(static_cast<short>((button.left + button.right - caption_width) / 2),
               static_cast<short>(button.bottom - 6));
        DrawText(const_cast<char*>(caption.data()), 0, static_cast<short>(caption.size()));
        button_boxes.insert(button_boxes.begin(), button);
        right = static_cast<short>(right - 80);
    }
    int answer = -1;
    EventRecord event;
    while (answer < 0) {
#if defined(VERITY_MAC_AUDIO)
        PumpAudio();
#endif
        SystemTask();
        if (!GetNextEvent(mDownMask | keyDownMask, &event))
            continue;
        if (event.what == keyDown) {
            const char c = static_cast<char>(event.message & charCodeMask);
            if (c == '\r' || c == 3)
                answer = default_button;
            else if ((c == 0x1B || (c == '.' && (event.modifiers & cmdKey))) && cancel_button >= 0)
                answer = cancel_button;
        } else {
            Point where = event.where;
            GlobalToLocal(&where);
            for (std::size_t i = 0; i < button_boxes.size(); ++i)
                if (PtInRect(where, &button_boxes[i]))
                    answer = static_cast<int>(i);
        }
    }
    impl_->copy_all = true;
    impl_->Redraw();
    SetPort(saved);
    return answer;
}

} // namespace verity::classic

namespace classic {

std::uint32_t ResourceTicks()
{
    return TickCount();
}

#if defined(VERITY_MONO_SURFACES)
static unsigned long loads_started;

void LoadPendingMapGraphics()
{
    loads_started = TickCount();
    while (!MapLoadsHeld()) {
        if (FreeMem() < 48L * 1024)
            break;
        if (!verity::classic::LoadOneGraphic(FreeMem() >= 112L * 1024))
            break;
        mac_tcp_prefetch();
    }
}
#endif

bool MapLoadsHeld()
{
#if defined(VERITY_MONO_SURFACES)
    constexpr long kNearlyFull = 24L * 1024;
    return TickCount() - loads_started >= 2 || verity::classic::g_cushion == nullptr || FreeMem() < kNearlyFull;
#else
    return false;
#endif
}

} // namespace classic
