"""Tests for planning the SE floppy set without modifying the input assets."""

import random
import shutil
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from se_diskset import ASSET_HEADER, FORMAT_MARKER, SE_SETTINGS, build, plan, require_audio


class DiskPlanTest(unittest.TestCase):
    def test_full_install_includes_effects_map_and_jukebox_music_only_once(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            installer = root / "installer"
            installer.touch()
            data = root / "data"
            for rel in ("sfx/sfx001.wav", "mfx/mfx001.mid", "jbox/jbox001.mid"):
                path = data / rel
                path.parent.mkdir(parents=True)
                with self.assertRaisesRegex(ValueError, "se_audio.py"):
                    require_audio(data)
                path.write_bytes(b"audio")
            require_audio(data)
            full, = plan(b"app", installer, installer, data, SE_SETTINGS, preload="off")
            files = {name: contents for name, contents, _ in full.files}
            self.assertIn(b"sound = off\rmusic = off\r", files[":Verity Settings"])
            self.assertNotIn(b"\n", files[":Verity Settings"])
            for rel in ("sfx:sfx001.wav", "mfx:mfx001.mid", "jbox:jbox001.mid"):
                self.assertEqual(files[":Verity Data 1:" + rel][ASSET_HEADER.size:], b"audio")
            update, = plan(b"app", installer, installer, data, SE_SETTINGS, app_only=True)
            self.assertFalse(any(name.startswith((":Verity Data ", ":Verity Settings")) for name, _, _ in update.files))

    def test_preload_only_large_server_files_and_never_ship_cache_with_updates(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            installer, readme, settings = root / "installer", root / "readme", root / "settings"
            for file in (installer, readme, settings):
                file.touch()
            data = root / "data"
            for name in ("maps/00001.emf", "maps/00002.emf", "maps/other.emf", "PUB/DAT001.EIF",
                         "pub/dtn001.enf", "pub/readme.txt", "pub/dat003.exe", "data/dat001.edf"):
                path = data / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(b"A" * (8191 if "00002" in name else 8192))

            def names(**options):
                disks = plan(b"app", installer, readme, data, settings, **options)
                return {name.rsplit(":", 1)[1] for disk in disks for name, _, _ in disk.files}

            self.assertEqual(names() - names(preload="off"), {"00001.emf", "DAT001.EIF", "dtn001.enf"})
            self.assertIn("dat001.edf", names(preload="off"))
            self.assertEqual(names(app_only=True), {"Verity Update v3", "Verity Installer", "READ ME",
                                                    "VerityClassic.part1"})
            with self.assertRaises(ValueError):
                names(preload="typo")

    def test_split_asset_uses_the_remainder_of_the_app_disk(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            data = root / "data"
            data.mkdir()
            (data / "large.e1p").write_bytes(random.Random(4).randbytes(900_000))
            installer = root / "Installer"
            installer.touch()
            disks = plan(b"app", installer, installer, data)
            self.assertEqual(len(disks), 2)
            self.assertTrue(all(disk.room >= 0 for disk in disks))

    def test_server_cache_is_not_packed(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            data = root / "data"
            files = {
                "maps/00001.emf": b"map",
                "PUB/dat001.eif": b"pub",
                "data/dat001.edf": b"client table",
                "gfx/gfx001.e1p": b"graphics",
            }
            for name, contents in files.items():
                path = data / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(contents)
            installer = root / "Installer.bin"
            readme = root / "README.txt"
            installer.touch()
            readme.touch()

            disks = plan(b"app", installer, readme, data)
            payload = {name: contents for disk in disks for name, contents, _ in disk.files
                       if name.startswith(":Verity Data ")}
            self.assertEqual({name: contents[ASSET_HEADER.size:] for name, contents in payload.items()}, {
                ":Verity Data 1:data:dat001.edf": b"client table",
                ":Verity Data 1:gfx:gfx001.e1p": b"graphics",
            })
            self.assertEqual((data / "maps/00001.emf").read_bytes(), b"map")
            self.assertEqual((data / "PUB/dat001.eif").read_bytes(), b"pub")

    def test_headers_describe_final_bytes_and_split_order(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            data = root / "data"
            data.mkdir()
            blobs = {
                "extra.wav": random.Random(2).randbytes(805_000),
                "track.mid": random.Random(3).randbytes(805_000),
                "dat.edf": b"repeat " * 4000,
            }
            for name, raw in blobs.items():
                (data / name).write_bytes(raw)
            installer, readme = root / "installer", root / "readme"
            installer.touch()
            readme.touch()
            disks = plan(b"app", installer, readme, data)
            split = []
            for disk in disks:
                self.assertIn((FORMAT_MARKER, b"", "r"), disk.files)
                for name, payload, _ in disk.files:
                    if not name.startswith(":Verity Data "):
                        continue
                    filename = name.rsplit(":", 1)[1]
                    base = filename.split(".vpart")[0]
                    magic, length, crc, flags, piece = ASSET_HEADER.unpack_from(payload)
                    self.assertEqual((magic, length, crc), (b"VDF1", len(blobs[base]), zlib.crc32(blobs[base])))
                    if piece:
                        split.append((base, piece, flags, payload[ASSET_HEADER.size:]))
                    else:
                        self.assertEqual(flags, 1)
                        self.assertTrue(payload[ASSET_HEADER.size:].startswith(b"LZ4C"))
            self.assertEqual([(name, piece, flags) for name, piece, flags, _ in split],
                             [("extra.wav", 1, 2), ("extra.wav", 2, 0), ("track.mid", 1, 2), ("track.mid", 2, 0)])
            for name in ("extra.wav", "track.mid"):
                self.assertEqual(b"".join(raw for base, _, _, raw in split if name == base), blobs[name])

    @unittest.skipUnless(all(shutil.which(tool) for tool in ("hformat", "hmount", "hcopy", "hvol", "humount",
                                                            "hattrib", "hls")),
                         "requires hfsutils")
    def test_disk_one_text_has_editor_metadata_and_macroman_cr(self):
        with tempfile.TemporaryDirectory() as work:
            root = Path(work)
            readme, settings = root / "README.txt", root / "Verity Settings.txt"
            readme_original = "\ufeffCaf\u00e9\r\n\r\nSecond\rThird\n".encode()
            settings_original = "# Journ\u00e9e\nline = direct:127.0.0.1:8078\n".encode()
            readme.write_bytes(readme_original)
            settings.write_bytes(settings_original)
            installer = root / "Installer.bin"
            installer.touch()
            (root / "empty").mkdir()
            disk, = plan(b"app", installer, readme, root / "empty", settings)
            disk.files = [entry for entry in disk.files if entry[0] != ":Verity Installer"]
            image, = build([disk], root, raw_images=True)
            subprocess.run(["hmount", image], check=True, capture_output=True)
            try:
                marker = root / "marker.bin"
                subprocess.run(["hcopy", "-m", FORMAT_MARKER, marker], check=True, capture_output=True)
                self.assertTrue(marker.read_bytes()[73] & 0x40)
                for name, expected in (("READ ME", b"Caf\x8e\r\rSecond\rThird\r"),
                                       ("Verity Settings", b"# Journ\x8ee\rline = direct:127.0.0.1:8078\r")):
                    with self.subTest(file=name):
                        listing = subprocess.check_output(["hls", "-l", f":{name}"], text=True)
                        self.assertIn("TEXT/ttxt", listing)
                        result = root / name
                        subprocess.run(["hcopy", "-r", f":{name}", result], check=True, capture_output=True)
                        self.assertEqual(result.read_bytes(), expected)
            finally:
                subprocess.run(["humount"], check=True, capture_output=True)
            self.assertEqual(readme.read_bytes(), readme_original)
            self.assertEqual(settings.read_bytes(), settings_original)


if __name__ == "__main__":
    unittest.main()
