# EO Verity Classic Mac

**EO Verity for Classic Mac OS: 68k and PowerPC, System 6 to Mac OS 9.**

![EO Verity Classic Mac in the game on a Quadra 800: the yard outside the start house, after a fight with a piglet](classic/docs/images/q800-in-game.png)

*A Quadra 800 with System 7.5.3, in the game (emulated[^emu]).*

EO Verity Classic Mac is [EO Verity](https://github.com/ExileStudios/eo-verity)'s own Endless Online client, compiled
for the classic Macintosh. The game's code is Verity's, unchanged: the client units in `client/game`, built with
[Retro68](https://github.com/autc04/Retro68) for the 68000, the 68020 and later 68k processors, and PowerPC. What is
new is the Mac underneath it: a Toolbox backend for Verity's platform layer (windows, events, QuickDraw drawing in
colour and in 1 bit, files, fonts, the line to the game), in [classic/](classic/README.md). Every place where the
Mac build does something other than Verity does is listed, with the reason, in
[classic/docs/DEVIATIONS.md](classic/docs/DEVIATIONS.md).

A classic Mac has no TCP/IP that Verity's code can use directly, so the client reaches the game through a small
**bridge** on a modern PC: a modem on the Mac's modem port dials it (over a phone line, or a WiFi modem over the
network), or a null-modem cable or MacTCP reaches it. The bridge relays the game's bytes unchanged to an unchanged EO
Verity server; the Mac runs the whole game protocol itself. A Mac with Open Transport or MacTCP on a network can also
connect to the server directly.

It is an early version, played in emulators only so far.

## Status

| machine (emulated[^emu]) | System | build | result |
| --- | --- | --- | --- |
| Quadra 800 | 7.5.3 | 68020 | **in the game**: logs in, opens a chest, walks out to the next map, talks to a quest giver, fights |
| Power Mac G4 | Mac OS 9.2.2 | PowerPC | **in the game**: logs in, opens a chest, walks out to the next map, talks to a quest giver, fights |
| Macintosh SE, 4 MB | 6.0.8 | 68000 | **in the game**, in 1 bit: logs in, opens a chest, walks out to the next map, talks to a quest giver, fights |
| Macintosh Plus, 4 MB | 6.0.8 | 68000 | **in the game**, in 1 bit: logs in, opens a chest, walks out to the next map, talks to a quest giver, fights |
| Macintosh SE, 4 MB | 6.0.2, 6.0.3, 6.0.5, 6.0.8; Finder and MultiFinder | 68000 | opens to the title screen |
| Macintosh SE, 4 MB | 7.0.1 | 68000 | does not open: the Finder says 3,328K is needed and 3,178K is free |
| Macintosh SE, 2 MB | 6.0.8 | 68000 | does not open: an alert says it ran out of memory, and what to do |
| any real Mac | | | untested since a tester's SE stopped at start-up ("unimplemented trap"; fixed in emulation) |

## Screenshots

| | |
| --- | --- |
| ![The start house on a Quadra 800, a chest open](classic/docs/images/q800-chest.png) | ![The yard outside the start house on a Power Mac G4 with Mac OS 9.2.2, among the piglets](classic/docs/images/ppc-os9-in-game.png) |
| Quadra 800, System 7.5.3, 68020 build: in the game, a chest open (emulated[^emu]) | Power Mac G4, Mac OS 9.2.2, PowerPC build: in the game, in the yard (emulated[^emu]) |
| ![The yard outside the start house on a Macintosh SE in 1 bit, after a fight with a piglet](classic/docs/images/se-in-game.png) | ![The Adventurer's quest dialog on a Macintosh SE in 1 bit](classic/docs/images/se-quest.png) |
| Macintosh SE, 4 MB, System 6.0.8, 68000 build: in the game in 1 bit, after a fight (emulated[^emu]) | Macintosh SE: the Adventurer's quest dialog (emulated[^emu]) |
| ![The yard outside the start house on a Macintosh Plus in 1 bit](classic/docs/images/plus-in-game.png) | ![The Adventurer's quest dialog on a Quadra 800](classic/docs/images/q800-quest.png) |
| Macintosh Plus, 4 MB, System 6.0.8, 68000 build: in the game, in the yard (emulated[^emu]) | Quadra 800: the Adventurer's quest, its first page (emulated[^emu]) |

[^emu]: In emulators: Basilisk II (Quadra 800), QEMU's mac99 machine (Power Mac G4) and PCE (Macintosh SE and Plus).

## Playing

You need:

- **A Mac**: a 68020, 68030 or 68040 Mac with System 7 or later, or a PowerPC Mac with Mac OS 8 or 9. The app asks
  for a 24 MB partition (16 MB at the least). The 4 MB build for the SE and other 68000 Macs is not playable yet;
  it needs System 6.0 or later and a 3,328K partition (3.25 MB), which on a 4 MB Mac means System 6. Under the
  Finder it takes all free memory (keep the RAM cache small); under MultiFinder give it its memory size. System 7
  leaves a 4 MB SE about 3,178K, too little: at 3,100K and 3,150K it ran out of memory before the title screen.
- **The bridge** on a PC (Python 3.10 or newer, and pyserial for a serial port): `classic/bridge/eo_bridge.py`,
  dialed by a Hayes modem on the Mac's modem port (a phone line, or a WiFi modem), reached over a null-modem cable,
  or over the network through MacTCP or Open Transport. Or no bridge: the server directly over Open Transport or
  MacTCP. [classic/docs/HARDWARE.md](classic/docs/HARDWARE.md) has the setups and the app's `Verity Settings` file.
- **An EO Verity server** for the bridge to connect to (its host and port): your own, or one you're allowed to use.
- **The game's data**: Verity's asset folder, made from your own copy of the game, in a `data` folder beside the
  app.

The CI builds two disk images: `EO-Verity-Classic-Mac-<version>-68k.dsk` (68020 and later) and
`EO-Verity-Classic-Mac-<version>-PPC.dsk`. They hold the app only: no game data, no Apple ROM, System disk or System
file. Copy the app beside its `data` folder, start the bridge:

```
python -I classic/bridge/eo_bridge.py --serial COM3 --baud 19200 --server <server host>:<port>
python -I classic/bridge/eo_bridge.py --listen 0.0.0.0:47400 --server <server host>:<port>
```

and start EO Verity on the Mac.

## Building

The client builds in Retro68's Docker image, from the top of this repository:

```
docker run --rm -v "$PWD:/src:ro" -v "<build folder>:/build" -e VERITY_TARGETS="68020 ppc" \
    ghcr.io/autc04/retro68 bash /src/classic/mac/build.sh
```

`VERITY_TARGETS` takes any of `68020`, `ppc` and `68000`. Each writes `<build folder>/<target>/VerityClassic.bin`
(MacBinary), `.dsk` (an HFS disk) and `.APPL`. The 68000 build is the small-memory one for 4 MB Macs; it links its
own C++ library, made as [classic/docs/DEVIATIONS.md](classic/docs/DEVIATIONS.md) ("The C++ library") describes. The
CI ([.github/workflows/classic.yml](.github/workflows/classic.yml)) runs the bridge's tests and builds the 68020 and
PowerPC disk images. [classic/README.md](classic/README.md) has the layout and the details.

## Credit

A port of [EO Verity](https://github.com/ExileStudios/eo-verity), with Verity's full history kept. Verity's own
code files are unchanged; everything Mac-specific is under `classic/`. Verity's updates merge in from its
repository, and `classic/tools/upstream_changes.sh` lists what changed upstream since the commit the classic build
matches.

Endless Online's game data is not in this repository.

## License

MIT. See [LICENSE](LICENSE).
