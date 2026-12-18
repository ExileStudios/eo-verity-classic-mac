# Changelog

EO Verity Classic Mac's version is the `VERSION` file in this folder. The CI's disk images carry it in their names.

## Unreleased

- Map and PUB downloads show bytes received and total bytes in the connection status box. The count updates once a second and starts over for each file or part.
- Low Resource Mode shows the first loading frame when you select a character. It requests missing files after 400 ms instead of waiting for the animation and loads the interface in batches between network polls.
- Fixed periodic pauses while walking and attacks that stopped after a few swings with Control or Command held. Both rendering modes use the same corrected clock.
- Macintosh SE: the installer now ejects the last floppy after copying it, before assembling the app on the hard drive.
- PowerPC: reduce the pause before "Loading Game" and keep music buffered while the interface graphics load.
- Macintosh SE: title, login, account creation and character selection reuse the previous frame. Typing, hovering and blinking the caret update individual controls. The compact client spends less time polling keys, drawing text and catching up after a slow frame. Install the app-only update; no new assets are needed.
- Normal windowed mode keeps its 32-bit colours and no longer tints white sprites and skill bars yellow. PowerPC now requests 32 MiB instead of 24 MiB to leave room for rebuilding the menu at logout. The minimum remains 16 MiB.
- Macintosh SE: confirm the connection before loading a form so a slow disk cannot hold up the server handshake. Opening Login from the title now reuses the artwork already on screen.
- PowerPC: fixed a Low Resource Mode crash at "Loading Game" after character selection. The app-only update is enough.
- Control or Command now registers by itself, without a second key or mouse event. The title shows the configured TCP hostname instead of the `setup.ini` placeholder.
- PowerPC buffers music separately from short sound effects to cover slow frames and loading. Colour drawing skips unchanged screen rows and avoids scaling same-size copies.
- Colour builds accept `low_resource = on`, `off`, or `auto` in `Verity Settings`. `on` keeps colour but uses lighter 16-bit drawing even in windowed mode.
- `Verity Settings` now accepts DNS names as well as IPv4 addresses for TCP connections. The Mac's configured DNS resolver gets its own two-minute lookup budget before connecting.
- Low Resource Mode selects lighter drawing and network handling at launch on slower or memory-constrained Macs. The compact client always uses it; a Mac in standard mode sees no prompt.
- Full SE disks can seed missing large maps and PUBs for dial-up. Set `VERITY_SE_PRELOAD=off` to omit them. Use `--app-only` for smaller upgrades that leave game data and settings alone.
- The PowerPC and compact builds play WAV effects and MIDI via Sound Manager. Set `sound` and `music` in `Verity Settings`. Full SE sets now include audio; app-only disks leave it installed.

## 0.1.2

Fixes for an iMac G3 and a Macintosh SE on PPP, found by a tester on real hardware.

- iMac G3: the game froze at "Loading game" after downloading new data. Downloads were written to a file named
  `./pub/dat001.eif` in the data folder instead of the `pub` folder, and old files were never deleted, so the game
  loaded old or missing data in place of what it had just downloaded. Paths with slashes now resolve to Mac paths for every file call, and deleting a file works.
- iMac G3: in a window (`Fullscreen = off`) a white bar covered the top of the game and clicks landed 20 pixels off.
  The window now shows the game's client area and clicks map to it. On a 640 x 480 screen the menu bar hides so the
  whole frame fits, and clicks outside the game window no longer reach it.
- Macintosh SE on PPP at 2400 bps: MacTCP sends run in the background with a 120 s timeout, and a link over TCP end
  to end uses full-size frames without its own fast resends. The server's ping allowance still limits very slow
  lines (see `docs/HARDWARE.md`).

## 0.1.1

A fix for the Macintosh SE, found by a tester on a real SE.

- On System 6.0.3 and earlier the 68000 build stopped the Mac with a system error (ID 12, an unimplemented
  trap) as it opened: it called `Gestalt`, which came with System 6.0.4. It now reads what the Mac has once at
  start-up and calls nothing newer without a check; System 6 opens files without System 7's `PBHOpenDF`. A Mac that
  can't run the game (System before 6.0, a partition under the minimum), a trap the Mac lacks, and running out of
  memory now end in a plain alert that says why, never a bomb or a silent return to the Finder. That includes a heap
  with no room for a code segment, which also stopped the Mac with "unimplemented trap" (Retro68's segment loader
  calls `DebugStr`; a 2 MB Mac under the Finder did so before the first screen). The minimum partition is 3.25 MB:
  under MultiFinder on the SE, 3.1 MB ran out of memory before the title screen.

## 0.1

The first version: EO Verity's own client code on Classic Mac OS.

- Verity's `client/game` built with Retro68 for the 68000, the 68020 and later, and PowerPC, on a Toolbox backend for
  Verity's platform layer: windows, events, QuickDraw surfaces (colour, and 1-bit on black-and-white Macs), files
  through the File Manager, fonts read when first used.
- The line to the game: Verity's TCP transport carried over the Mac's modem port, or over MacTCP, to a bridge on a
  modern PC that relays the game's bytes to an unchanged EO Verity server.
- Modem dialing: the app drives a Hayes modem on the modem port (set-up, dial, `CONNECT`, hang-up), shows the rate
  the modems agreed, and times the link for it; hardware handshaking above 9600 bps, so the port can run at 57600
  while the line runs at whatever it negotiates. The bridge takes each call's rate from the Mac, and `--rtscts` for a
  modem of its own. A WiFi modem dials the bridge's `--listen` as `host:port`.
- A direct line for Macs on a network (Mac OS 9's Open Transport, or MacTCP): `direct:a.b.c.d:port` connects the
  game to the server itself, no bridge.
- A `Verity Settings` text file beside the app, for the player's own settings without ResEdit.
- The compact data set (LZ4 graphics packs and fonts, about 10.4 MB installed with all maps) and a set of numbered
  800K DiskCopy 4.2 floppies with an installer, for an SE whose 20 MB disk it shares with the System.
- A small-memory build for 4 MB Macs such as the SE: 1-bit surfaces and bitmaps, graphics read a bitmap at a time
  from a 1-bit data pack, map layers sized to the map, the SE's own C++ library, and a segment map. The data pack
  cuts the interface, the wood buttons and the character sprites for 1 bit rather than dithering them as pictures.
- Tested in emulators: in the game on a Quadra 800 (System 7.5.3), a Power Mac G4 (Mac OS 9.2.2), and in 1 bit on
  a Macintosh SE and a Plus with 4 MB (System 6.0.8); the SE and the Power Mac through an emulated Hayes modem
  at 2400 bps, the Power Mac at 33600; the SE installed from the 800K floppy set.
- Every place the Mac build differs from Verity is listed in `docs/DEVIATIONS.md`.

Known start-up costs, measured in the emulators, to profile:

- Quadra 800: about 20 s from a character's Login to the game, behind the client's "Please wait" tip box. The
  client holds the box until its reply timeout has run 50 animation ticks, and the Quadra's ticks come slowly.
- Power Mac G4: about 8 s after Login before the tip box shows, the screen unchanged. The server has answered by
  then. What the client does next is read the map file and the four data files for their checksums, from the
  emulated CD the test disk is on; the Quadra does the same in under a second.
