// The classic Macintosh host: verity::host::Host on the Toolbox (System 6 and later, every 68000 and PowerPC Mac).
//
// It is to this build what SdlHost is to EO Verity's own: the clock (TickCount), the player's input (GetNextEvent,
// turned into the Windows and DirectInput key codes the game reads), the picture (the game's 640 x 480 frame shown in
// a window, as 1-bit dithered pixels on a black-and-white Mac), the clipboard (the Scrap Manager) and message boxes.
// Nothing above it changes: the game units and the platform layer run as they do on Windows, Linux and the web.
//
// A screen smaller than the frame (the SE's 512 x 342) shows a viewport of it: the frame keeps Verity's coordinates,
// and input is translated back into them. docs/DEVIATIONS.md, "The screen".
#pragma once

#include <verity/host/Host.h>

#include <cstdint>
#include <string>
#include <vector>

namespace verity::classic {

// The Toolbox managers every application starts (QuickDraw, fonts, windows, menus, TextEdit, dialogs, the cursor),
// and key-up events. Called once, first thing.
void InitToolbox();

// A start-up trace line drawn on the screen, in builds with VERITY_TRACE (a test aid; nothing otherwise).
void Trace(const std::string& line);

// Test runs on the small-memory build: the live blocks of 16 KB or more and the code that made them (TraceNew.cpp).
void TraceLargeBlocks();
void NoteLarge(void* block, std::size_t size);

// The small-memory build: the map's graphics let go during play, as at a change of map (GameMemory.cpp), the ground's
// tiles only with `ground`; false outside the game.
bool ReleaseMapGraphics(bool ground);
// The map graphics no frame drew in the last `idle` age passes or more (the least recently drawn; a graphic in the
// game's draw range, on the screen or next to it, is drawn every pass and never idle): how many were freed.
int PurgeIdleGraphics(int idle);
// The map's loading queues drained `rounds` rounds of one per layer (GameMemory.cpp): how many graphics were loaded.
int LoadQueuedGraphics(int rounds);
// The same for the ground's tiles only (small), while memory is too short for the rest.
int LoadQueuedGround(int rounds);

// A short line about the connection (the modem's CONNECT rate), drawn in a box at the window's bottom-left corner
// over the game's picture for eight seconds.
void ShowLineNotice(const std::string& text);

// Test runs: the link handed the game bytes from the server (a script's "wait data" and "wait quiet").
void ScriptNoteData();

class MacHost final : public host::Host {
public:
    struct Options {
        std::uint64_t exit_after_ms = 0; // > 0: ask the program to close after this long (unattended runs)
    };

    explicit MacHost(const Options& options);
    ~MacHost() override;
    MacHost(const MacHost&) = delete;
    MacHost& operator=(const MacHost&) = delete;

    bool ok() const { return ok_; }
    const std::string& error() const { return error_; }
    std::uint64_t frames_presented() const { return frames_presented_; }
    // The last Present's cost in milliseconds (the conversion to the screen and the copy), for the status line.
    std::uint32_t last_present_ms() const { return last_present_ms_; }

    std::uint64_t NowMs() override;
    void Sleep(std::uint32_t ms) override;
    std::vector<host::Event> PollEvents() override;
    void Present(const gfx::PixelBuffer& frame, const gfx::Rect& area) override;
    std::string ClipboardText() override;
    void ShowMessage(const std::string& title, const std::string& text) override;
    int AskMessage(const std::string& title, const std::string& text, const std::vector<std::string>& buttons,
                   int default_button, int cancel_button) override;

    // The part of the frame the window shows (its top-left corner in frame coordinates).
    void SetViewportOrigin(int x, int y);

private:
    struct Impl;
    Impl* impl_ = nullptr;
    Options options_;
    bool ok_ = false;
    std::string error_;
    std::uint64_t frames_presented_ = 0;
    std::uint32_t last_present_ms_ = 0;
    bool exit_requested_ = false;
};

} // namespace verity::classic
