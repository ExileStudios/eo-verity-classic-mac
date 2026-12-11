# Changelog

EO Verity Classic Mac's version is the `VERSION` file in this folder. The CI's disk images carry it in their names.

## Unreleased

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
