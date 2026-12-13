# classic/

![EO Verity Classic Mac in the game on a Quadra 800: the yard outside the start house, after a fight with a piglet](docs/images/q800-in-game.png)

*A Quadra 800 with System 7.5.3, in the game (emulated in Basilisk II). More screenshots are in the
[README at the top](../README.md#screenshots).*

Everything EO Verity Classic Mac adds to [EO Verity](https://github.com/ExileStudios/eo-verity): the classic Mac
backend, the bridge, their tools and docs. What the project is, its status, and how to play and build are in the
[README at the top](../README.md); this page is the map of this folder.

## Builds

| build | for | memory (the app's partition) |
| --- | --- | --- |
| 68000 (small memory) | the Macintosh SE, Plus, Classic and every 68k Mac, System 6.0 and up (4 MB: System 6) | 3.5 MB (3.25 MB at the least): 1-bit surfaces, a 1-bit data pack, a segment map |
| 68020 | 68020, 68030 and 68040 Macs, System 7 and up, in colour | 24 MB (16 MB at the least) |
| PowerPC | Mac OS 8 and 9 | 24 MB (16 MB at the least) |

[docs/DEVIATIONS.md](docs/DEVIATIONS.md) ("Two builds") has what the small-memory build changes and why. Its
graphics come from a 1-bit data pack made with `tools/egf1bit.py pack` from your own game files.

## Layout

Everything is under `classic/`, apart from the README and the CI workflow (`.github/workflows/classic.yml`); the
rest of the repository is EO Verity as upstream has it.

```
classic/
  mac/       the client: build.sh, CMakeLists.txt, the Toolbox backend (src/), the link to the bridge (src/link/),
             header shims (shim/), resources (rsrc/), the segment map, the form generator (tools/), and the
             800K disk set's installer (installer/)
  fonts/     the licences, README and corresponding source of the game's text faces (below)
  patches/   the small-memory build's patches to its own copy of Verity's files (docs/DEVIATIONS.md, "Patches")
  bridge/    the bridge (Python): eo_bridge.py, its line handling (mac_port.py) and the link (eo_link.py)
  tools/     egf1bit.py (the SE's 1-bit data pack and its LZ4 compact form); se_diskset.py (the 800K disk set);
             upstream_changes.sh (what changed upstream since TRANSLATED_FROM)
  tests/     the bridge's tests: python -I classic/tests/bridge_test.py; modem_sim.py (an emulated Hayes modem)
  docs/      DEVIATIONS.md (where the Mac build differs from Verity, and why), HARDWARE.md (connecting a real Mac),
             LINK.md (the link), UPSTREAM.md (portable fixes suggested upstream), images/ (the READMEs' screenshots)
  TRANSLATED_FROM   the eo-verity commit the classic build matches
  VERSION, CHANGELOG.md
```

## Fonts

The game draws its text with the `.eofont` faces from Verity's release assets (`verity/fonts/`), the same files the
web client uses: MS Sans Serif made from Wine's `sserife.fon` (GNU LGPL 2.1 or later) and Arial made from Liberation
Sans (SIL Open Font License 1.1). No Microsoft font is used. The classic build reads them as they are (the SE's
compact data set holds them LZ4-compressed). `fonts/` has their licences, their README (the sources and the change
notice) and the LGPL's corresponding source, as Verity's tools package ships them; anything that ships the faces
ships that folder with them.

## Upstream

Verity's updates merge in from its repository (the `upstream` remote, fetch only). After a merge,
`tools/upstream_changes.sh` lists the client, compat and platform files that changed since `TRANSLATED_FROM`, to
check against the Mac build and its deviations. Verity's own workflows for its other platforms are not in this
repository; a merge that brings one back drops it again. [docs/UPSTREAM.md](docs/UPSTREAM.md) lists the fixes
suggested back.

## License

MIT. See [LICENSE](LICENSE).
