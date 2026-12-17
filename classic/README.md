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
| PowerPC | Mac OS 8 and 9 | 32 MB (16 MB at the least) |

[docs/DEVIATIONS.md](docs/DEVIATIONS.md) ("Two builds") has what the small-memory build changes and why. Its
graphics come from a 1-bit data pack made with `tools/egf1bit.py pack` from your own game files.

**Low Resource Mode** starts automatically at 100 MHz or below, below 32 MiB of physical RAM, or below a 20 MiB application partition. On colour Macs, put `low_resource = on` in **Verity Settings** beside the app and restart to force lighter drawing. Use `off` to disable it or `auto` (default) for detection. The compact build always uses it. An alert appears before the title when the mode is active. This mode reduces effects and uses a 16-bit windowed surface on colour Macs; it does not lower the minimum memory sizes above or require different assets.

### Installing from 800K disks

Open **Verity Installer** on disk 1, select a new or existing Verity folder on the hard drive, and insert the numbered disks as prompted. The installer ejects the last floppy before assembling the app on the hard drive. Wait for **Done** before quitting.

An upgrade removes the old app, leftover app parts and any old Verity installer in the target folder. It checks the size and CRC-32 of each installed asset against the unpacked asset on the floppies and skips unchanged files. It preserves existing settings, configuration files, and downloaded maps/PUBs. A cancelled install may have updated some assets and removed the old app; rerun with the complete set before playing. Don't mix disks from the older set with these.

Disk 1's **READ ME** and **Verity Settings** are MacRoman text files with Mac line endings, associated with TeachText/SimpleText. The installer copies **Verity Settings** beside the app with that association intact.

**For code-only updates**, pass `--app-only` instead of `--data` to `classic/tools/se_diskset.py` and select an existing compact installation. No settings, graphics, or downloads are included. The installer checks for compact graphics and an EDF before removing the old app. Use a full install when the data format or assets change.

**For a full install**, stage server-matching maps and PUBs in `maps` and `pub` below `--data`. `VERITY_SE_PRELOAD=large` (default) includes only numbered maps and PUBs at least 8 KiB before compression. Set `VERITY_SE_PRELOAD=off` for faster lines. `--preload large|off` overrides the environment. Existing cache files always win. Run the packer in an environment with `hfsutils` and the optional Python `lz4` package for the smallest sets; without `lz4` it uses the built-in greedy encoder.

```sh
python3 classic/tools/se_diskset.py --app VerityClassic.bin --installer VerityInstaller.bin \
    --data staged-data --readme classic/tools/se_disks_readme.txt --raw --out full
python3 classic/tools/se_diskset.py --app VerityClassic.bin --installer VerityInstaller.bin \
    --app-only --readme UPDATE.txt --raw --out update
```

Use separate output folders for each set. The environment variable affects packaging, not gameplay, and does not add files to an app-only update.

### SE and PowerPC audio

Edit **Verity Settings** beside `VerityClassic` in TeachText or SimpleText, then restart. Add these lines if upgrading an older installation. `sound` controls WAV effects and ambient loops; `music` controls map and jukebox MIDI. Either can be `on` or `off`. Missing keys keep the corresponding `setup.ini` setting.

```ini
sound = on
music = on
```

The SE template (`tools/se_settings.txt`) sets both off. The PowerPC template (`tools/ppc_settings.txt`) sets both on. Install the template as `Verity Settings` with MacRoman encoding, CR line endings and Finder type/creator `TEXT/ttxt`. The disk tool does this automatically for the SE. Full installs include `sfx` (WAV), `mfx` (MIDI) and `jbox` (MIDI); app-only updates do not modify them or the settings.

The PowerPC client plays 16-bit stereo at 44.1 kHz. The SE uses 8-bit mono at about 11 kHz. Both use the Sound Manager and synthesize MIDI without requiring a SoundFont. The instruments are approximations.

Before packing a full SE set, stage audio from your own 0.0.28 files alongside the graphics and maps:

```sh
python3 classic/tools/se_audio.py --from /path/to/0.0.28 --out /path/to/staged-data --compact-wav
```

Omit `--compact-wav` for original WAVs (recommended for PowerPC), or omit `--out` to measure without writing. Both modes copy the MIDI files unchanged and leave the input directory alone. The SE installer unpacks the disk tool's LZ4C compression.

From the repository root, the portable mixer and MIDI tests can be run with:

```sh
c++ -std=c++20 -DVERITY_MONO_SURFACES -Iclassic/mac/shim -Iplatform/include \
    classic/tests/se_audio_test.cpp classic/mac/src/audio/MonoMixer.cpp classic/mac/src/audio/MidiSynth.cpp \
    platform/src/audio/Music.cpp -o /tmp/se-audio-test
/tmp/se-audio-test
```

For the PowerPC mixer, run the following inside the build container after configuring `ppc`. The generated headers include the Mac mixer's activity and shutdown hooks. Both test programs accept a staged data folder as an optional argument to also parse every WAV and MIDI file.

```sh
c++ -std=c++20 -Iclassic/mac/shim -I/build/ppc/verity-patched/platform/include -Iplatform/include \
    classic/tests/se_audio_test.cpp classic/mac/src/audio/MidiSynth.cpp \
    /build/ppc/verity/platform/src/audio/Mixer.cpp platform/src/audio/Music.cpp -o /tmp/ppc-audio-test
/tmp/ppc-audio-test
```

## Layout

Everything is under `classic/`, apart from the README and the CI workflow (`.github/workflows/classic.yml`); the
rest of the repository is EO Verity as upstream has it.

```
classic/
  mac/       the client: build.sh, CMakeLists.txt, the Toolbox backend (src/), the link to the bridge (src/link/),
             header shims (shim/), resources (rsrc/), the segment map, the form generator (tools/), and the
             800K disk set's installer (installer/)
  fonts/     the licences, README and corresponding source of the game's text faces (below)
  patches/   compact build patches and low-resource/ runtime hooks on staged copies (docs/DEVIATIONS.md, "Patches")
  bridge/    the bridge (Python): eo_bridge.py, its line handling (mac_port.py) and the link (eo_link.py)
  tools/     egf1bit.py (the SE's 1-bit data pack and its LZ4 compact form); se_diskset.py (the 800K disk set);
             se_audio.py (original or compact WAV effects and original MIDI for the disk set);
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
