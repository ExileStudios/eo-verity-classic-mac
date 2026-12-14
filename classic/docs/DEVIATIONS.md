# Deviations from EO Verity

EO Verity Classic Mac runs **EO Verity's own client code** on the classic Macintosh: the game units of `client/game` and
`client/adapt`, compiled unchanged by Retro68's GCC for the 68000 and for PowerPC. What is new is a classic-Mac
backend for Verity's platform layer. This file lists every place where the Mac build does something other than
Verity does, and why. Anything not listed here is meant to behave exactly as Verity does; a difference found
that isn't listed is a bug.

The upstream commit the classic build matches is in [../TRANSLATED_FROM](../TRANSLATED_FROM);
`tools/upstream_changes.sh` lists what changed upstream since.

## How the code gets to the Mac

| | Verity | classic | why |
| --- | --- | --- | --- |
| Compiler | clang / MSVC / Emscripten, C++20 | Retro68's GCC (16.1), C++20, `-Os`, `-fsigned-char -fwrapv` | the only maintained C++ compiler for the 68000 and classic PowerPC |
| Address of a temporary | clang `-Wno-address-of-temporary` | `-fpermissive` on the five units that do it: Gfx_game, Gfx_interface, Gfx_menu, Sys_players, TMainForm | the same construct (`BltFast(x, y, s, &GetRect(...), f)`, SEMANTICS.md #22); GCC spells the allowance differently |
| Releases | packages per platform | Retro68 builds; the CI makes the disk images | |

## Planned and recorded deviations

Each entry gets its exact details, and a screenshot where it shows, when it lands.

1. **Minimum memory: 4 MB.** Measured on the 68000 build: about 1.07 MB of game code plus 0.31 MB of exception
   tables, before the libraries and the backend.
2. **`MapController` sized to the loaded map** (small-memory build only). Verity's `MapController` holds twelve
   fixed 250 x 250 arrays: 1,375,272 bytes on the 68000, whatever the map. Without a smaller form the client does
   not fit 4 MB. See "Patches" below for exactly how.
3. **Screen.** On a Mac with a 640 x 480 or larger screen, Verity's layout runs 1:1. Where the frame doesn't fit below
   the menu bar (a 640 x 480 screen, such as an iMac's), the menu bar is hidden while the game runs and the window
   starts at the screen's top. Below the bar, the chat bar and status line were cut off. The window shows the game's
   client area, as SdlHost does: in setup.ini's windowed mode (`Fullscreen=off`) that is the form below its caption
   on Verity's 640 x 500 desktop. Shown from the frame's top, the windowed game sat under a white bar 20 pixels high
   and every click landed 20 pixels from the pointer (an iMac G3, Dec 14). The SE and the Plus have a
   512 x 342 screen, and there the game still draws its 640 x 480 frame unchanged: same coordinates, same game-view
   logic, no gameplay changes. The host shows that frame at 1:1 pixels, in pieces laid out to fill the whole screen.
   The menu bar is hidden while the game runs and comes back at quit. Each piece is a rectangle of the frame placed
   somewhere on the screen (`classic/mac/src/ScreenLayout.cpp`). Mouse positions map back through the same pieces,
   so every control works where it is shown.
   - **Game:** the map's view shrinks to 512 x 162 (frame rows 54 to 215, the player in the middle), with the HUD's
     bars and the back button over its top. Under it, in order:
     - a tool bar: the panel's six tabs and five buttons and the chat bar's icons in one row. The panel's text box is
       too wide for its two icon columns beside it on 512 pixels;
     - the chat bar in its frame: its left 500 pixels, where the typing shows, and its right end;
     - the panel's text box whole, its scroll bar included, so no line the game wraps to the box is cut. The sword's
       strip is dropped;
     - the status line in its frame: its left 437 pixels (the message) and its right 75 (the clock).
   - **Title:** the logo at the top left, the menu's buttons down the left and the log-in box at its own place in
     the artwork's lower right, where the characters stand.
   - **Character select:** the three slots down the right. The artwork's character is on the left, with the Create,
     Password and back buttons.
   - **Windows the game opens** (dialogs, chests, shops, message boxes) are pieces of their own, on top. A window
     here is any plain copy of 100 x 60 or more, narrower than the frame, onto a frame-sized surface (the TDxDraw.cpp
     patch notes each one). Copies that touch are one window. It sits where the piece showing its top left corner
     puts it (on the map's view, at its place there), moved in to fit the screen. A moved piece whose part of the
     frame the window covers (the character screen's Create and Password buttons, under its message boxes) keeps its
     last picture while the window is up, rather than show a slice of the window. In the game, a frame shown with no
     map pass since the last (text drawn between passes, such as the status line's clock) keeps the last pieces: it
     saw none of the windows each pass draws, and built afresh an open chest or dialog flickered to a clipped view of
     itself in the map's piece. Every other screen of the game shows the frame's middle 512 x 342 with its windows the
     same way.
4. **1-bit graphics** (small-memory build). Verity's 16-bit DirectDraw surfaces are 1-bit surfaces with masks, behind
   Verity's own `TDx_DrawSurface` calls. Colour comes in through an ordered dither, and alpha blends come out as
   dithered greys. Details in "Surfaces" below.
5. **Drawing speed.** Verity's draw calls are kept as they are. The backend may skip copying screen areas that did
   not change. On the compact Macs' game screen, where only part of the map's view is shown, two of the game's map
   draws are cut down (`mac/shim/classic/MapCull.h`, the TMainForm.cpp, TDxDraw.cpp and Gfx_game.cpp patches):
   - while the game draws the map, a copy onto the frame that lies wholly outside the shown part is skipped; it could
     never reach the screen;
   - a map graphic that could not reach the shown part, or a 32-pixel band round it, is not asked for: the game's
     draw range reaches past the frame, and what it asks for is loaded and kept (`classic::MayShow`, the TMainForm.cpp
     patch; its size is not known before it loads, so each layer's check allows for its tallest graphics);
   - the ground (floor tiles and their shadows, the layer every pass draws first) is kept from the last pass as a
     picture of the shown part and a margin round it, 64 pixels to the sides and 32 above and below, inside the
     game's view (`mac/src/GroundCache.cpp`, 18 KB). When the view has not moved, the picture is put back and the
     game's ground loops don't run; when it has scrolled, the picture is put back moved and the loops draw only the
     strips the move uncovered, at the margin's outer edge, off the screen: a scroll shows ground the picture
     already holds. The picture is dropped when a map loads, and on a map whose ground
     animates, at each frame of the animation. While a tile or shadow the loops wanted is not loaded yet (the map's
     graphics come back a few at a time after the small-memory build lets them go), each pass draws the ground whole
     over the moved picture, so a missing tile shows as it last was rather than black.
     Everything over the ground is drawn every pass as in Verity.
6. **compat runtime.** No threads (the client creates none; `TThread`/`TCriticalSection` are single-threaded) and
   no `std::filesystem` (the File Manager instead). Details in "The C++ library" and "Files" below.
7. **The network.** Verity's own packet code runs on the Mac; the bridge carries its bytes over the serial line
   (the link's relay mode), compressing the link only.

## The Mac backend

`classic/mac` builds Verity's client for the Mac: every unit of `client/game` and `client/adapt`, the form code
Verity's own `tools/client/Dfm.cpp` makes from `TMainForm.dfm`, `compat/core`, and Verity's platform layer. It
replaces only the parts that talk to a host operating system:

| Verity | classic | file |
| --- | --- | --- |
| `SdlHost` (window, input, clock, boxes) | `MacHost`: a Toolbox window, `GetNextEvent` turned into the VK and DIK codes the game reads, `TickCount`, the frame dithered to 1 bit and copied where it changed | `mac/src/MacHost.cpp` |
| `legacy/Entry.cpp` | `MacEntry.cpp`: the same steps (host, data folder, fonts, `WinMain`) | `mac/src/MacEntry.cpp` |
| `TcpTransport` / `WebSocketTransport` | `LinkTransport`: the game's TCP bytes over the modem port to the bridge (the link's relay mode), through a Hayes modem that dials the bridge when a dial command is set (the link timed for the modem's `CONNECT` rate, shown to the player), or with the Line setting `tcp:a.b.c.d:port` the same link over a TCP connection to the bridge's `--listen` through the MacTCP driver; with `direct:a.b.c.d:port` the game's bytes go over TCP to the server itself, no bridge | `mac/src/LinkTransport.cpp`, `mac/src/MacTcp.c` |
| `compat/core/src/Paths.cpp` | HFS partial pathnames; HFS already ignores case | `mac/src/MacFiles.cpp` |
| `compat/core/src/Thread.cpp` | not built: `mac/shim/compat/Thread.h` declares the same classes for one thread | `mac/shim/compat/Thread.h` |
| command line and environment | the `'STR#'` 128 settings resource (line rate, data folder, test exit time, line, modem set-up, dial, handshake), then the player's `Verity Settings` text file beside the app (`docs/HARDWARE.md`) | `mac/rsrc/verity.r`, `mac/src/Settings.cpp` |
| (SDL's own checks of the system it runs on) | `MacSystem`: what the ROM and System have, read once at start-up; the start-up check; a plain alert, never a bomb, for a Mac that can't run the game | `mac/src/MacSystem.cpp` |

**Older Systems.** The 68000 build runs from System 6.0 on, and a trap a System doesn't have is never called:

- `Gestalt` (trap `A1AD`) came with System 6.0.4. On 6.0.3 and earlier it is the ROM's unimplemented trap, and
  calling it stops the Mac with a system error, ID 12 (an unimplemented trap): the 68000 build did so on every
  System before 6.0.4, under the Finder and MultiFinder alike, just after it was opened (seen on the emulated SE with
  System 6.0.3). The System's version now comes from `SysEnvirons` (System 4.1 on), and `Gestalt` is called only
  where the trap table has it.
- `PBHOpenDF` (an `_HFSDispatch` selector) is System 7's; System 6 opens files with `PBHOpen`, which on a file opens
  its data fork too. The installer does the same.
- Every slot of the trap table that holds the ROM's unimplemented routine is pointed, while the game runs, at a
  handler that shows a plain alert naming the trap and quits; the slots are put back at exit and before any alert.
  Retro68's run time stops the same way: its segment loader calls `DebugStr` when the heap has no room for a code
  segment, and without MacsBug the routine in that slot (`_Debugger`, not the ROM's unimplemented one) also stops
  the Mac with ID 12, "unimplemented trap". With no debugger installed the handler takes that slot too, and the
  alert says the game ran out of memory. The guard goes in before the C++ constructors (an entry in the `.init` section, which Retro68's start-up
  calls first), and the guard, the handlers and the alert are in Retro68's Runtime segment (the `.relocvars`
  section), in memory from launch: a heap with no room for the 1.25 MB "Main" segment (a 2 MB Mac under the Finder)
  stops there, before any of the game's code is loaded.
- A partition under the `SIZE` resource's minimum (System 6's Finder without MultiFinder gives an application all
  the memory there is, whatever `SIZE` asks), and anything the game throws (out of memory), stop with the same alert
  saying what happened and what to do, in place of a beep and the Finder.

The Line setting `tcpmodem:a.b.c.d:port` runs the modem's dialing and the link over a TCP connection to something
that carries a modem's serial line (a modem server; in the tests, `tests/modem_sim.py`). It is how the Mac OS 9 build's
modem path was tested in QEMU, whose serial port carries nothing (below).

The TCP line is for Macs and emulators whose serial port cannot reach the bridge. Measured: QEMU's mac99 ESCC
under Mac OS 9.2.2 carried no byte in either direction, while its
Ethernet (sungem) took a DHCP lease on the first boot. It uses the MacTCP driver's Control calls rather than Open
Transport's API: Mac OS 7.5 to 9 serve MacTCP's interface through Open Transport, and a non-Carbon PowerPC
program reaches Open Transport's own API only through Apple's static glue library, which Retro68 does not have
and the project cannot ship. The link protocol runs over it unchanged, reliability layer and all.

Keys: Command and Control are both the game's Ctrl; Control-click and Command-click are the right button. Cmd-Q
asks the game to close, as the window's close box does in Verity.

`client/adapt/MapPrefetch.cpp` is replaced by `mac/src/MapPrefetch.cpp`, which does nothing. Verity's version
gathers a map's bitmap ids for the browser's asset store; natively that store's prefetch calls do nothing, so the
native build gathers the ids and drops them. On a 68000 the gathering alone (all 250 x 250 cells of nine layers)
takes seconds at each map change.

## Two builds

- **The faithful build** (68020 and PowerPC targets): Verity's code exactly as above, with its 16-bit surfaces and
  fixed map arrays. It needs about 12 MB or more, which a 68030, 68040 or PowerPC Mac has.
- **The small-memory build** (`VERITY_SMALL_MEMORY`, on for the 68000 target): the same, plus what makes it fit a
  4 MB Mac such as the SE: the patches below, the 1-bit surface backend (item 4) and a segment map that keeps
  library code the client never calls out of memory.

## Patches

Where a header shim or a backend change can't do it, the small-memory build applies a patch to its own copy of
Verity's code. Verity's files in this repository are never edited. Each patch is in `classic/patches/`, named for the
file it changes. The build applies them with no fuzz. If one no longer applies after an upstream sync, the configure
stops and names it.

| patch | change | why |
| --- | --- | --- |
| `client-game-Gfx_menu.cpp.patch`, `client-game-Gfxprotection.cpp.patch`, `client-game-Packetproces.cpp.patch` | `GfxController::CreateGameGraphics` destroys the menu's artwork surface, and entering the game (the welcome reply) its backdrop; `MenuGraphics::LoadArtwork` and `LoadBackground` create them again (640 x 480) when a menu screen is next built | Each is a 640 x 480 surface (75 KB as mono planes) that only the menu screens (and the world loading's tip box, on the backdrop) draw. On the SE, entering the game failed for want of a 56 KB block while it stayed in memory; without it the start map loads. The menu screens load their artwork every time they're built, so they look the same |
| `client-game-Mapprotection.h.patch` | `MapController`'s twelve `[250][250]` layers become `classic::MapGrid` (`mac/shim/classic/MapGrid.h`) | Storage for the loaded map's own size (the start map is 13 x 13: 4 KB instead of 1.34 MB). The game indexes `layer[x][y]` as before and reads what the array would hold: cells outside the map read 0, as the game's clearing leaves them. Cells outside the map keep what the game writes there compactly: the value most of them share (the map's fill tile in the ground layer, which the game fills everywhere; 0 in the others), a bit each while a sweep of the layer is on its way, and any others one by one. The ground layer no longer takes the full 125 KB. One difference: an index that runs off the whole array, which in Verity reads a neighbouring field, reads 0 |
| `platform-src-legacy-Graphics.cpp.patch` | `TBitmap::LoadFromResourceID` keeps the bitmap as 1-bit planes (`classic::MonoBitmap`) | Verity keeps a bitmap in its file's format: the title alone is 600 KB at 16 bits, more than the SE has to spare. A loaded bitmap only ever reaches the mono display, so its planes are all the game can see of it |
| `platform-src-legacy-Graphics.cpp.patch` | `TCanvas::TextOut` takes its ink through `classic::ContrastInk` (`mac/shim/classic/MonoText.h`) | On a 1-bit surface, light text over white or dark text over black would not show ("Surfaces" below) |
| `platform-src-legacy-TDxDraw.cpp.patch` | `TDx_DrawSurface::Lock` lends the area through `PixelBuffer::LockRaw`; `Unlock` calls `UnlockRaw` | A mono surface has no 16-bit rows to lend. Lock gives the game a 16-bit copy of the locked area and Unlock writes it back, dithered (see "Surfaces"). For any other surface, LockRaw returns the buffer's own rows, as Verity's Lock does |
| `platform-src-legacy-TDxDraw.cpp.patch` | `BltFast` notes a plain copy of 100 x 60 or more onto a frame-sized, non-primary surface outside the map's pass (`classic::NotePopup`) | The compact Macs' layout shows the game's windows as pieces of their own (item 3 above). The copy itself is unchanged |
| `client-game-TMainForm.cpp.patch` | The map pass is marked (`classic::BeginMapDraw`, `EndMapDraw`); the ground and shadow loops run only when `classic::BeginGround` says so, and `classic::EndGround` puts the kept ground back; a tile or shadow not yet loaded calls `classic::GroundIncomplete`; the loading screen drops the kept ground; each layer's draw-range check also asks `classic::MayShow`, so a graphic that could not reach the shown part is not asked for, loaded or kept | Item 5 above: the SE drew about one map frame a second on a busy map. The loops' own code is unchanged |
| `client-game-Gfx_sprites.cpp.patch` | A walking player whose last two step cells are not drawn yet shows the matching first-half cell (and one whose first two are not, the standing cell) | Verity draws a player's last two step cells only once it starts to walk, a group or four at a time every fourth timer tick. On the SE that is a step or more later, and until then every other frame of each step was an empty cell: the player vanished for a frame |
| `client-game-Sys_players.cpp.patch` | The player's own character also has its last two step cells drawn once its first two are, before it first moves | The same vanishing frame, for the one character the player watches: its whole walk is ready before the first step, and the fallback above covers everyone else |
| `client-game-Sys_npc.cpp.patch`, `client-game-Sys_player.cpp.patch` | `DrawBalloon` moves a speech balloon that the shown part of the map cuts inside it (`classic::KeepInShown`) | The compact Macs show 512 x 162 of the map's 620 x 300: a character near that edge had its balloon cut off (one line of two, or half its width), where the colour build shows it whole. A balloon wholly outside stays unseen, as its speaker is |
| `platform-src-legacy-TDxDraw.cpp.patch` | `~TDx_DrawSurface` takes the object off the one-plane and keyed lists (`classic::ForgetSurface`) | The lists name surfaces by address: a tile made later at a closed window's address came out white ("Surfaces") |
| `platform-src-legacy-TDxDraw.cpp.patch`, `client-game-Gfx_game.cpp.patch` | `BltFast`, `Blt`, `BlitClippedAlpha` and `BlitClippedHalfBlend` skip a copy that `classic::CulledInMap` says lies wholly outside the shown part of the map (or, while the ground is drawn for a scroll, outside the uncovered strips) | Item 5 above. Off the compact game screen, and outside the map pass, nothing is skipped |

## Surfaces

Verity keeps every surface as 16-bit 565 pixels in little-endian byte order (`platform/include/verity/gfx/PixelBuffer.h`).
`mac/shim/verity/gfx/PixelBuffer.h` replaces that header. It has the same class and formats, plus a storage field on
`PixelFormat`. Only the display's surfaces change (`kFormatRgb565`, the format `TDx_Draw::SetDisplayMode` gives them).
Bitmaps loaded from the game's files keep Verity's storage, except in the small-memory build, where a `TBitmap`
keeps the same two planes as a mono surface (`mac/shim/classic/MonoBitmap.h`, through the Graphics.cpp patch):
an eighth of the 16-bit size. Pack bitmaps are copied in as they are; a DIB is converted pixel by pixel as
drawing it would convert it (the key stays the key). `mac/src/gfx/PixelBuffer.cpp` and `mac/src/gfx/Blit.cpp`
replace Verity's two files: they are Verity's code plus the new storage, marked `classic:`.

- **Faithful build: the Mac's byte order.** The display's 16-bit pixels are stored big-endian on a big-endian Mac.
  Verity's `Gfx_alpha.cpp` reads and writes locked surfaces as 16-bit words, two pixels at a time as an `int`
  ([UPSTREAM.md](UPSTREAM.md)). That is right only when the words are in the processor's own order, so with this
  change the game's alpha blends come out right on the Mac with no game code changed.
- **Small-memory build: mono surfaces.** Two bits a pixel: an ink plane (1 = black, as QuickDraw draws it) and an
  opaque plane (the pixel isn't the colour key; every key the game sets is black, 0x0000).
  - Size: the fixed surfaces take 0.8 MB instead of 6.4 MB.
  - Drawing: Set dithers a colour with a 4 x 4 ordered dither at the pixel's place, its luminance stretched first so
    light colours (from 160) are solid white and dark ones (under 48) solid black: the game's text fields, bars and
    fills come out clean, and only true mid-tones are dithered. Get reads back white (0xFFFF), near-black (0x0001)
    or the key (0).
  - Black on a one-plane surface (the display, the back buffer, window backgrounds): 0 is the colour key, but such a
    surface is never a keyed copy's source, so there Set, Fill and a plain copy's key pixels draw 0 as black. Drawn
    as no ink, the game's black text and fills came out white.
  - Copies: keyed and plain copies between mono surfaces go a byte at a time through both planes. Stretches between
    mono surfaces (the game's mirrored sprites) read and write the planes' bits directly, each column's source worked
    out once per call. Verity's per-pixel loop there multiplied and divided 64-bit numbers for every pixel, which
    the 68000 does in software: half of a map frame on the SE. Anything else takes Verity's own pixel-by-pixel path
    through Get and Set.
  - The screen: the ink plane goes to the screen as it is.
  - Locked surfaces (the game's alpha blends): the game gets a 16-bit copy of the area. The blend's greys are
    dithered when it is written back.
  - Text: the game draws much of its text in light colours over the colour build's mid-tone wood (the message
    boxes' titles). At 1 bit that wood is white or black, and light text over white, or dark text over black, would
    not be there. A line of text whose ink falls on the same side as most of what lies under it is drawn in the other
    colour, pure black over white or pure white over black; text that already stands out is drawn as asked.
  - The plane rows' offsets, the dither's luminance and the map layers' cells are worked out with 16-bit multiplies
    (one MULU.W on the 68000): the library's 32-bit multiply they compiled to took a quarter of a busy map's frame.
    Locked areas are read and written back from the planes directly.
  - A screenshot saved through `TDx_DrawSurface::SaveToFile` isn't meaningful from a mono surface.
  - The primary surface and its back buffer keep the ink plane only (`PixelBuffer::OpaqueOnly`, through the
    TDxDraw.cpp patch). Neither is ever a keyed copy's source, so their opaque plane was never read for drawing.
    Every pixel of theirs counts as opaque: Get gives white or near-black there, never the key. That saves 75 KB on
    the SE (780 KB free at the title instead of 706).
- **Faithful build: the screen's depth.** Verity's window takes whatever the desktop shows. A colour Mac's main
  screen can be set below 256 colours, and a Mac II family machine starts in black and white until the Monitors
  control panel says otherwise. So at launch, when the main screen is below 8 bits and `HasDepth` says it can show 8,
  `mac/src/MacEntry.cpp` sets it to 256 colours with `SetDepth` (32-Bit QuickDraw), as classic Mac games did. The
  old depth comes back when the program ends.

## The C++ library

Retro68's libstdc++ and newlib leave out some things Verity's code uses. Each gap is filled in `mac/shim`, which comes
first on the include path, never by editing Verity's code:

- `std::mutex`, `std::recursive_mutex`, `std::condition_variable` (`mac/shim/mutex`, `mac/shim/condition_variable`):
  the library was built without threads. With one thread a lock has nothing to wait for.
- C99 math in `std` (`std::lround`, `std::exp2` and the rest, `mac/shim/classic_prelude.h`): newlib has the
  functions, but libstdc++ does not bring them into `std`.
- `thread_local` is `static` (`classic_prelude.h`): there is no thread pointer on a classic Mac. Its two uses are a
  variable in an unnamed namespace (compat's random state) and one in a function (Blit's scratch columns), where
  the two mean the same with one thread.
- `open`, `stat`, `fstat`, `unlink` (`mac/src/MacFiles.cpp`): Retro68's open asks for write access to every file, so
  nothing opens from a CD or a locked disk. Its stat and fstat always fail, so `std::filesystem::exists` would always
  be false. Its unlink always fails, so the game's `remove` of the old map and pub files before a download did
  nothing. The build links its own copy of Retro68's system calls with those four renamed out of the way.
  Their paths go through `MacPath`. Verity writes downloaded maps and pub files with a `std::ofstream` on
  `./maps/00192.emf` and `./pub/dat001.eif`, which reach `open` as they are, not through compat's `PathFopen`. HFS
  takes `/` as part of one name, so a download went to a file named `./pub/dat001.eif` in the data folder. The game
  had already deleted the real one, and its pub loader then looped forever looking for it. On Mac OS 9 that froze the
  whole Mac at "loading game" (an iMac G3, Dec 14). A path with no `:` and a `/` or `\` now becomes the HFS partial
  pathname `ResolvePath` makes.
- `chdir`, `getcwd`, `symlink` and other calls libstdc++'s filesystem code refers to (`mac/src/PosixStubs.c`): they
  fail with `ENOSYS`. Verity never reaches them on the Mac. `mkdir` makes the folder with the File Manager.
- Locale facet ids, PowerPC only (`mac/src/LibraryIds.c`). libstdc++ keeps each facet's `locale::id` as weak data.
  In the PowerPC link, `num_get<char>::id`, the last word of `locale-inst.o`'s zero-filled data, held an address
  instead of an index on Mac OS 9, and the first `std::ifstream` stopped with an error of type 2. The file gives the
  40 weak ids strong definitions in its own data, and every reference uses those. Measured: the ids then read 0, 1,
  4 and 3 (ctype, codecvt, num_put, num_get) and streams work. The 68000 build links ELF and doesn't need this.
- The SE's C++ library. The SE build links its own libstdc++, built with Retro68's m68k compiler from Retro68's GCC
  16.1.0 sources, `libstdc++-v3` alone and out of tree: `--disable-wchar_t` (Verity's code has no wide strings) and
  `-ffunction-sections -fdata-sections`, so `--gc-sections` drops every function the program doesn't reach,
  including the other string ABI's. The toolchain image `mac68k-retro68:se-libstdcxx` is Retro68's own with only
  the 68000 `libstdc++.a`, `libsupc++.a` and `bits/` headers replaced. The 68020, 68040 and PowerPC libraries are
  Retro68's. A single ABI isn't possible with the new string: GCC 16's configure turns the old one on whenever the
  dual ABI is off. Measured on the emulated SE: code 2,537 KB to 2,248 KB (the C++ library's segment 536 KB to
  305 KB), and the title screen with 532 KB free instead of 269 KB (largest block 261 KB).

## Code size

Build options only; no Verity code changes, and both builds use them. Code per step, measured on the 68000 build
(the linked program's CODE segments; `mac/CMakeLists.txt`):

| step | code | free heap at start on a 4 MB SE |
| --- | --- | --- |
| Retro68's defaults, `-Os` | 3,072 KB | 755 KB |
| `-ffunction-sections -fdata-sections`, `--gc-sections`: only what something refers to is linked | 2,506 KB | 1,329 KB |
| `-fno-rtti` (Verity has no `dynamic_cast` or `typeid`; exceptions keep their type information) | 2,503 KB | |

With both, the PowerPC build still shows the title screen on Mac OS 9. What's left of the C++ library is mostly the
classic locale: its constructor makes every standard facet, for `char` and `wchar_t` and in both string ABIs, so
their code stays linked though Verity only uses `char` streams.

## Files

Verity's code writes paths the Windows way (`gfx\gfx001.egf`). On the Mac, `compat::ResolvePath` turns them into
HFS partial pathnames (`:gfx:gfx001.egf`), relative to the data folder. At start-up the data folder (`data`, beside
the application) becomes the default directory, which matches the original running beside its data. The font
folder is listed with the File Manager (`std::filesystem::directory_iterator` needs `opendir`, which isn't there).

Graphics libraries are read one bitmap at a time (`mac/src/asset/Assets.cpp`, in place of Verity's
`platform/src/asset/Assets.cpp`). Natively Verity's `LoadLibraryA` reads a whole `.egf` and keeps it. The gfx folder
is 127 MB, and `gfx021.egf` alone is 25 MB, more than a classic Mac's partition. On OS 9 the faithful build stopped
out of memory on the first large library. Here every `.egf` is a "bitmap library", the hook Verity's browser build
uses (`IsBitmapLibrary`, `ReadBitmap`). Its resource directory is walked once by seeking, following
`res/PeResources.cpp` (the first language of each integer id), and each bitmap is read from the disk when the game
asks for it. Checked on the host: all 15,624 bitmaps of the 25 libraries are identical to `PeResources::Find` on the
whole file. Other files are still read whole, with their size taken first rather than grown a byte at a time.

Fonts are read when the game first asks for them (`mac/src/text/FontLibrary.cpp`, in place of Verity's
`platform/src/text/FontLibrary.cpp`). Natively every `.eofont` is read at start-up: Verity's 56 faces took about
2.9 MB of heap on Mac OS 9. Here start-up reads only each face's header (name, point size, bold), 11 KB for all
56 on the SE, and `Find` reads a whole face the first time it is asked for. Checked on the host: all 56 faces, looked
up by name, size and bold, have the same metrics and glyphs as with Verity's file.

The SE's data pack (the small-memory build). The 127 MB of 16-bit graphics doesn't fit the SE's disks, and every
bitmap would be dithered at load time. `classic/tools/egf1bit.py pack` turns each `gfxNNN.egf` into a
`gfxNNN.e1p`: every bitmap dithered to 1 bit (Atkinson, the classic Mac's dither) with its colour-key mask, each
row PackBits-compressed. The game's interface (`gfx002`: panels, bars, buttons) is the exception: it is cut at one
luminance with no dither. Its panels are mid-tone fills under black text, and dithered they became a grey
checkerboard that hid the chat, the news and the labels. Cut flat, the fills are white and the frames and dark bars
black, so the game's black text stays legible on a 1-bit screen (and the library shrinks from 477 to 276 KB). The
dialogs' wood boxes are cut by region (`DIALOGS`): a plain cut turned their grain into speckle and their light wood
frames black. Their frame is a white fill with black rules, their inner panels, which hold the game's light text,
black, and the lettering painted on the frame black. The menus' message boxes are black inside their inner rule,
title strip included, under their light title and text. The menus' wood buttons (the title's, Create, Password,
the slots' Login and Delete, the dialogs' Ok, Cancel and the rest) are cut by colour (`PLATES`): cut flat, the light
streaks of the grain stayed as dashes across a black plate, and the buttons looked broken. Each is a black plate inside
a white rule with its cream lettering and the screws' grey faces white; its hover look is the same plate inverted,
white with black lettering, inside the black outline. The character sprites (the bodies, the paperdoll's hair,
armour, boots, hats, weapons and shields, and the NPCs: `SPRITE_LIBRARIES`) are not dithered as pictures: Atkinson's
dither turns the dark tones most of them are drawn in to solid black, and the hair came out a black block on each side
of the face, without its strands. Each sprite's edge is black, so it stands off the dithered ground, and the tones
inside are spread between two levels (the hair's own, for its darker drawing) and ordered-dithered, which also keeps
a walk's frames from shimmering. All 25
libraries come to 11.0 MB. Where a `.e1p` sits beside the `.egf` name the game
asks for, `mac/src/asset/Assets.cpp` reads it instead, and `ReadBitmap` returns the bitmap as an `E1B1` blob (its
two planes). Checked on the host: for all 15,580 bitmaps, the blobs `Assets.cpp` returns hash the same as an
independent unpack of the packs, and have each `.egf` bitmap's size. The PowerPC and 68030+ builds read Verity's
own `.egf` files. The SE disk keeps only the font faces the game's code names: Arial and MS Sans Serif at 7, 8, 9,
10, 16 and 20 points, plain and bold (`FONTS` in `make_verity_disk.sh`). A list traced from one run left out MS Sans
Serif 7, the face of the chest's, the quest dialogs' and the speech bubbles' text, and those came out blank.

The compact data set, for a Mac whose disk the game shares with its System (a 20 MB SE disk): `egf1bit.py lz4 packs`
turns each `.e1p` into an LZ4 pack (magic `E1PZ`, the same index; each bitmap one LZ4 block holding its image and
mask planes), and `egf1bit.py lz4 files` turns the fonts and other large files into `LZ4F` files ("LZ4F", the raw
size as a big-endian 32-bit number, one LZ4 block). `Assets.cpp` and `mac/src/text/FontLibrary.cpp` read both
(`mac/src/asset/Lz4.h`); a font's header is read from the first part of its block alone. The graphics come to
5.3 MB in place of 11.0, the fonts to 0.2 MB. The installed game (app, compact data, all 289 maps) is about 10.4 MB.

The floppy set: the SE's floppy emulator takes 800K DiskCopy 4.2 images only, and the app alone is 2.4 MB.
`classic/tools/se_diskset.py` cuts the app's MacBinary into parts and fills numbered 800K disks ("Verity 1 of N")
first-fit with the compact data, LZ4-compressed again where that saves a tenth (`LZ4C`: "LZ4C", the raw size, then
chunks of at most 32 KB, each its raw and packed sizes, the high bit for a stored chunk, and its bytes), a file larger
than a disk split into `.vpartN` pieces. Disk 1 holds `Verity Installer` (`mac/installer/Installer.c`, plain C, a
console app of its own) and a READ ME. The installer, run from the hard disk folder the disks were copied into,
joins the app's parts into the app (both forks, its type, creator and Finder flags from the MacBinary header), merges
each disk's "Verity Data N" folder into `data`, joins the split files and expands the `LZ4C` ones, then deletes what
it used.

## Memory

The small-memory build keeps the SE's heap in few, large pieces, so that it doesn't end up with enough free memory
in total but no block large enough (seen on map 190: 81 KB free, none of it more than 12 KB).

- **malloc** (`mac/src/MacMalloc.c`, in place of Retro68's, which makes every block a Memory Manager block of its
  own): blocks of up to 256 bytes come from 8 KB pools, by size class, and a freed one is reused for the next of
  its class. Larger blocks are Memory Manager blocks as before.
- **A start-up reserve**: 64 KB taken low in the heap at start-up and given back just before the game's own graphics
  are made (`client-game-Gfxprotection.cpp.patch`), so that they find one room of that size.
- **Relocatable surfaces**: a mono surface's or bitmap's planes are a relocatable block (`classic::RelocatableBytes`),
  which the Memory Manager moves to gather free memory when a block is asked for. Their address is read again at every
  row access.
- **One-plane panels**: the game's large panels that are only ever copied plainly to the back buffer (the HUD's
  background, the paperdoll and book windows, the message and text boxes) keep an ink plane only, like the primary
  surface (`client-game-Gfx_game.cpp.patch`, `client-game-Gfx_interface.cpp.patch`, `classic::MarkOpaqueOnly`).
  The same goes for the backgrounds of the windows the game loads from its libraries: bank, barber, quest dialog,
  jukebox, social, stats, chest, musician and shop (`client-game-Tmainform.h.patch`, in the loaders
  `DEFINE_BANK_LOAD_SURFACE` and `DEFINE_LOAD_BACKGROUND`). It also covers every frame-sized surface, such as the
  game's drawing surface (the TDxDraw.cpp patch). None of these is ever a keyed copy's source. The one frame-sized
  surface that is, the menus' artwork (its characters are copied over the backdrop with a black key), keeps both
  planes (`classic::MarkKeyedSource`, `client-game-Gfx_menu.cpp.patch`). With one plane its see-through surroundings
  were drawn over the backdrop. Both lists name surface objects by address, so a surface object leaves them when it
  is destroyed (`classic::ForgetSurface`, the TDxDraw.cpp patch): a map tile or sprite made later at the address of a
  closed window's background came out as one opaque plane, white where it is see-through.
- **The map's graphics let go when memory runs low**: during play, the host checks the heap twice a second
  (`mac/src/GameMemory.cpp`):
  - Under 200 KB free, the map graphics least recently drawn are freed, the oldest first: those no frame drew in the
    last 8 age passes, then 4, 2 and 1, until 200 KB is free again. The game frees them itself after 16 to 120
    passes, which on the SE's few frames a second is many seconds of scrolling's worth. A graphic the last pass drew
    (the shown map and the band round it) is never freed this way, so nothing on the screen changes.
  - Only when that leaves no room for the cushion (below), and at most once in 10 s, every object, wall, mask, top,
    blend and item graphic is released: the same calls, in the same order, that the game makes at every change of
    map. The ground's tiles go too only if that still leaves no room. The map asks again for what it shows, and the
    game's loading queue brings it back over a few frames, the ground's kept picture standing in meanwhile. With the
    tiles let go every time, a walk into ground not yet loaded back showed black diamonds for seconds.
  An earlier version released everything under 96 KB free; on a busy map that came every few seconds in a fight, and
  the strips a scroll uncovered showed black until their tiles were back.
- **A cushion**: 48 KB kept aside (`mac/src/MacHost.cpp`, a `std::new_handler`), more than the largest single
  request seen in play (40 KB, in a fight; a 32 KB cushion could not meet it). A request the heap cannot meet
  lets it go and is met from it; the next poll frees graphics as above and makes the cushion again once one block
  of 56 KB is free. Surface memory (Memory Manager handles, `RelocatableBytes`) goes through the same handler
  before it gives up. Opening the quest dialog on a busy map stopped the SE out of memory without it (a 6 KB
  request with 11 KB free, none of it in one piece).
- **Map loads held while memory is short**: while the cushion is spent or under 24 KB is free, the game's timer
  does not load queued map graphics (tiles, tops, shadows, items, walls, objects, masks; `classic::MapLoadsHeld`,
  the TMainForm.cpp patch). The next one would take the room a window or a sprite needs. They load once graphics
  least recently drawn have been freed; meanwhile the ground shows its kept picture. People, effects and icons
  load as before.
- **The map's loading queues drained faster**: the game loads one queued graphic of each layer on every fourth pass
  of its loop. On the SE's one or two frames a second, a map just entered stayed black for half a minute. With 112
  KB or more free, the host makes the same calls for up to 10 ticks on each poll, so the map, or a scroll's new
  strip, fills in within seconds. From 48 KB, with map loads not held (below), it does so for the ground's tiles
  only: they are small, and at one every fourth pass a walk into new ground showed black for many seconds.

## Segments

The 68000 build's code is about 2.5 MB, more than half an SE's memory. Retro68 puts code in CODE segments and
loads one the first time something calls into it. `mac/segments.map` (the small-memory build's
`--mac-segments`) gives the code that a phase or a dialog alone needs segments of its own: start-up (the form's
construction, the configuration), sound (no sound backend on the SE yet), the title screens, shops and services,
social windows, boards and books, music boxes, the character panels, and the C++ library in two parts: its core
(strings, exceptions, type info, trees, new and delete; 44 KB) and its streams, locales and file system paths
(260 KB, plus Retro68's own locale segments), which only file loading and saving reach. Everything else stays in
Main.

`mac/src/Segments.cpp` can unload them (`VERITY_UNLOAD_SEGMENTS`): every two seconds, from
`MacHost::PollEvents`, where only Main's code is on the stack, each loaded segment it allows is passed to
`UnloadSeg`, which makes it purgeable; the next call locks it again without a disk read until the Memory Manager
takes the room. It is off. A segment that is purged and loaded again sits somewhere else, and a pointer the
program kept into it then leads into freed memory: Retro68 routes calls and vtables through the jump table, but
an address taken inside a segment (a callback, a `std::function`'s handlers) points into the segment itself. On
the SE, every run that unloaded segments ended in "unimplemented trap" once entering the game needed the room:
with every segment unloadable, without the start-up segment (the form's generated code binds its events with
`std::function`s made there), and with only the C++ library's streams and locales. Without unloading, the same
point ends in a clean out-of-memory. Test runs trace the segments in use and the free heap (`mem:` lines, and on
the SE a walk of the heap's blocks for a script's `mem` step).

The 68000 build also takes a 32 KB stack (`mac/src/MacEntry.cpp`, `SetApplLimit` before `MaxApplZone`) instead
of the 8 KB a 68000 Mac gives: with the segment map, start-up stopped with "stack collision with heap".

Measured on the emulated 4 MB SE (PCE, System 6.0.8), with the data pack and the segment map: 1,595 KB free going
into `WinMain` (1,259 KB before), and the title screen drawn from the pack with 269 KB free (largest block 186 KB).
At the title, 2.0 to 2.3 MB of code is in use: the game calls into most segments on every frame (its controls
update whether they are shown or not), so making them purgeable gives back little; the code that remains is Main
(1.26 MB) and the C++ library.

Online (the modem port to the bridge, the game's own low-memory loaders, `StaticSprites`/`Objects`/`Tiles=off`),
the SE logs in and shows the character screen; entering the game does not fit. At the character screen the
application heap (about 3.8 MB) holds 2,140 KB of code in use, 1,032 KB of data (five 640 x 480 surfaces of 75 KB,
28 blocks of 8 to 64 KB making 455 KB, the rest small) and 594 KB free. Entering the map takes another 530 KB
before a 640 x 352 surface (55 KB) finds no room: 68 KB free, largest block 30 KB. The pack's index no longer
stays in memory (`src/asset/Assets.cpp`: only the ids, and none where they run without a gap; a 4,000-bitmap
library had kept 64 KB). What would make the room: unloading code safely (the streams and locales alone are
340 KB), and surfaces without an opaque plane where nothing is drawn keyed from them.

## Translation mapping

Not used: the route chosen is compiling Verity's C++ (see the step-1 measurement in the history). If a unit ever has
to be translated, the mapping goes here first.
