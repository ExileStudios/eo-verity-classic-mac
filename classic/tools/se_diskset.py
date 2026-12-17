#!/usr/bin/env python3
"""The small-memory build as a set of 800K disks, for a Mac whose only way in is an 800K floppy (or a floppy emulator
that takes 800K images): DiskCopy 4.2 images "Verity 1 of N" ... "Verity N of N".

  disk 1     Verity Installer (mac/installer/Installer.c), the READ ME, the Verity Settings file (--settings), and
             the first part of the app
  then       the rest of the app as VerityClassic.part2, .part3, ... (one MacBinary file cut in pieces), then the
             data folder spread over folders "Verity Data 1", "Verity Data 2", ... in disk order. A data file larger
             than the room left is cut into name.vpart1, .vpart2, ... on the disks that follow. Each data entry starts
             with a VDF1 header carrying the final file's size and CRC-32.

The player opens Verity Installer from disk 1, selects a hard-drive folder, and inserts each numbered disk when
prompted. Full installs include staged audio and preload maps and PUBs >= 8 KiB unless VERITY_SE_PRELOAD=off.
Use --app-only instead of --data to update a previous installation without shipping any assets.
The README and settings inputs are UTF-8; disk 1 stores them as MacRoman TEXT/ttxt files with CR line breaks.

Runs where hfsutils (hformat, hcopy, hattrib) are: Linux, or the Retro68 / mac68k-matrix containers.

    python3 se_diskset.py --app VerityClassic.bin --installer VerityInstaller.bin --data DATA_FOLDER \
        --readme README.txt [--settings "Verity Settings.txt"] [--raw] --out OUT_FOLDER

Nothing here is Apple's: the disks hold no System. The game data is the user's own; the disks it writes are too.
"""

from __future__ import annotations

import argparse
import os
import re
import struct
import subprocess
import tempfile
import zlib
from collections.abc import Iterator
from pathlib import Path

DISK_BYTES = 819200  # an 800K disk: 1600 blocks of 512 bytes
ALLOCATION = 512     # hformat's allocation block on an 800K volume
FILE_COST = 512      # a catalog entry and its share of the B-tree, a cautious figure per file or folder
FREE_AT_START = 803840 - 16 * 1024  # hformat leaves 803,840 bytes free on an 800K volume; less a margin
MAX_DISKS = 99
FORMAT_MARKER = ":Verity Install v3"
UPDATE_MARKER = ":Verity Update v3"
PRELOAD_BYTES = 8 * 1024
SE_SETTINGS = Path(__file__).with_name("se_settings.txt")
AUDIO_FOLDERS = (("sfx", ".wav"), ("mfx", ".mid"), ("jbox", ".mid"))
SERVER_FILES = {"maps": r"[0-9]{5}\.emf", "pub": r"(dat[0-9]{3}\.(eif|ecf)|dtn[0-9]{3}\.enf|dsl[0-9]{3}\.esf)"}


def cost(size: int) -> int:
    return -(-size // ALLOCATION) * ALLOCATION + FILE_COST


class Disk:
    def __init__(self, number: int) -> None:
        self.number = number
        self.room = FREE_AT_START
        self.files: list[tuple[str, bytes | Path, str]] = []  # (HFS path, contents or a MacBinary file, mode)
        self.folders: set[str] = set()

    def new_folders(self, path: str) -> set[str]:
        parts = path.split(":")
        return {":".join(parts[:i]) for i in range(2, len(parts))} - self.folders

    def capacity(self, relative: str) -> int:
        folders = self.new_folders(f":Verity Data {self.number}:{relative}")
        return self.room - (len(folders) + 1) * FILE_COST - ASSET_HEADER.size

    def add(self, path: str, contents: bytes | Path, mode: str, size: int) -> None:
        folders = self.new_folders(path)
        self.room -= len(folders) * FILE_COST + cost(size)
        if self.room < 0:
            raise ValueError(f"disk {self.number} has no room for {path}")
        self.folders.update(folders)
        self.files.append((path, contents, mode))


CHUNK = 32 * 1024  # Installer.c's kChunk
ASSET_HEADER = struct.Struct(">4sIIBB2x")  # magic, unpacked size, CRC-32, flags (LZ4C=1, more=2), piece (0=whole)


def lz4c(data: bytes) -> bytes:
    """A file as the installer's 'LZ4C' stream: the magic, the whole size, then 32 KB chunks, each its size, its
    stored size (high bit set: stored as it is, where LZ4 does not help) and the bytes (Installer.c, StreamRead)."""
    import sys

    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from egf1bit import lz4_block

    out = bytearray(b"LZ4C" + struct.pack(">I", len(data)))
    for start in range(0, len(data), CHUNK):
        chunk = data[start:start + CHUNK]
        block = lz4_block(chunk)
        if len(block) >= len(chunk):
            out += struct.pack(">II", len(chunk), 0x80000000 | len(chunk)) + chunk
        else:
            out += struct.pack(">II", len(chunk), len(block)) + block
    return bytes(out)


def payload_files(data: Path, preload: str = "large") -> Iterator[Path]:
    if preload not in ("large", "off"):
        raise ValueError("VERITY_SE_PRELOAD must be large or off")
    for path in sorted(data.rglob("*")):
        relative = path.relative_to(data)
        if not path.is_file() or any(part.startswith(".") for part in relative.parts):
            continue
        folder = relative.parts[0].lower()
        if folder in SERVER_FILES:
            if preload == "off" or len(relative.parts) != 2 or path.stat().st_size < PRELOAD_BYTES:
                continue
            if not re.fullmatch(SERVER_FILES[folder], path.name.lower()):
                continue
        yield path


def classic_text(path: Path) -> bytes:
    try:
        return path.read_text(encoding="utf-8-sig").replace("\n", "\r").encode("mac_roman")
    except UnicodeError as exc:
        raise ValueError(f"{path}: expected UTF-8 text representable in MacRoman: {exc}") from exc


def require_audio(data: Path) -> None:
    for folder, extension in AUDIO_FOLDERS:
        if not any(p.is_file() and not p.name.startswith(".") and p.suffix.lower() == extension
                   for p in (data / folder).glob("*")):
            raise ValueError(f"no {extension} files in {data / folder}; stage audio with se_audio.py first")


def plan(app: bytes, installer: Path, readme: Path, data: Path | None, settings: Path | None = None, *,
         preload: str = "large", app_only: bool = False) -> list[Disk]:
    disks = []

    def fresh() -> Disk:
        if len(disks) == MAX_DISKS:
            raise ValueError(f"the installer supports up to {MAX_DISKS} disks")
        disk = Disk(len(disks) + 1)
        disk.add(UPDATE_MARKER if app_only else FORMAT_MARKER, b"", "r", 0)
        disks.append(disk)
        return disk

    first = fresh()
    first.add(":Verity Installer", installer, "m", installer.stat().st_size)
    text = classic_text(readme)
    first.add(":READ ME", text, "t", len(text))
    if settings is not None and not app_only:
        # The installer copies this beside the app on the target disk.
        text = classic_text(settings)
        first.add(":Verity Settings", text, "t", len(text))

    # The app, compressed: parts fill each disk in turn.
    stream = lz4c(app)
    part = 0
    position = 0
    while position < len(stream):
        disk = disks[-1] if disks[-1].room >= 8 * 1024 else fresh()
        part += 1
        size = min(len(stream) - position, disk.room - FILE_COST)
        disk.add(f":VerityClassic.part{part}", stream[position:position + size], "r", size)
        position += size
    if app_only:
        return disks
    if data is None or not data.is_dir():
        raise ValueError("a full install needs an existing data directory")
    # Best fit by allocated size, including directories that are not already on the disk.
    entries = []
    for path in payload_files(data, preload):
        raw = path.read_bytes()
        packed = lz4c(raw) if len(raw) + ASSET_HEADER.size > ALLOCATION else raw
        compressed = cost(len(packed) + ASSET_HEADER.size) < cost(len(raw) + ASSET_HEADER.size)
        entries.append((path.relative_to(data).as_posix().replace("/", ":"), packed if compressed else raw,
                        len(raw), zlib.crc32(raw), int(compressed)))
    entries.sort(key=lambda entry: -len(entry[1]))
    empty = Disk(0)
    empty.room -= cost(0)
    for relative, contents, length, crc, flags in entries:
        disk = min((d for d in disks if d.capacity(relative) >= len(contents)),
                   key=lambda d: d.capacity(relative), default=None)
        if disk is None and len(contents) <= empty.capacity(relative):
            disk = fresh()
        if disk is not None:
            payload = ASSET_HEADER.pack(b"VDF1", length, crc, flags, 0) + contents
            disk.add(f":Verity Data {disk.number}:{relative}", payload, "r", len(payload))
            continue
        piece = 0
        position = 0
        # HFS visits names in catalog order. Never end one split and begin another on the same disk.
        disk = disks[-1]
        if disk.capacity(relative) < 8 * 1024 or any(".vpart" in path for path, _, _ in disk.files):
            disk = fresh()
        while position < len(contents):
            if position:
                disk = fresh()
            piece += 1
            size = min(len(contents) - position, disk.capacity(relative))
            more = 2 if position + size < len(contents) else 0
            payload = (ASSET_HEADER.pack(b"VDF1", length, crc, flags | more, piece) +
                       contents[position:position + size])
            disk.add(f":Verity Data {disk.number}:{relative}.vpart{piece}", payload, "r", len(payload))
            position += size
    return disks


def diskcopy42(raw: bytes, name: str) -> bytes:
    """A DiskCopy 4.2 image of an 800K disk: the 84-byte header (name, sizes, checksums, 800K GCR, Mac format byte
    0x22, the private word 0x0100), then the blocks; no tag bytes."""
    checksum = 0
    for (word,) in struct.iter_unpack(">H", raw):
        checksum = (checksum + word) & 0xFFFFFFFF
        checksum = ((checksum >> 1) | ((checksum & 1) << 31)) & 0xFFFFFFFF
    title = name.encode("mac_roman")[:63]
    header = bytes((len(title),)) + title.ljust(63, b"\0")
    header += struct.pack(">IIIIBBH", len(raw), 0, checksum, 0, 1, 0x22, 0x0100)
    return header + raw


def build(disks: list[Disk], out: Path, raw_images: bool = False) -> list[Path]:
    out.mkdir(parents=True, exist_ok=True)
    images = []
    count = len(disks)
    with tempfile.TemporaryDirectory() as work:
        for disk in disks:
            name = f"Verity {disk.number} of {count}"
            raw = Path(work) / f"disk{disk.number}.img"
            raw.write_bytes(b"\0" * DISK_BYTES)
            subprocess.run(["hformat", "-l", name, str(raw)], check=True, capture_output=True)
            subprocess.run(["hmount", str(raw)], check=True, capture_output=True)
            try:
                for folder in sorted(disk.folders, key=lambda f: f.count(":")):
                    subprocess.run(["hmkdir", folder], check=True, capture_output=True)
                for path, contents, mode in disk.files:
                    if isinstance(contents, Path):
                        source = str(contents)
                    else:
                        source = str(Path(work) / "piece")
                        Path(source).write_bytes(contents)
                    copied = subprocess.run(["hcopy", "-r" if mode == "t" else f"-{mode}", source, path],
                                            capture_output=True, text=True)
                    if copied.returncode:
                        raise SystemExit(f"{name}: {path}: {copied.stderr.strip()}")
                    if mode == "t":
                        attributes = ("-t", "TEXT", "-c", "ttxt")
                    elif path in (FORMAT_MARKER, UPDATE_MARKER):
                        attributes = ("+i",)
                    else:
                        continue
                    tagged = subprocess.run(["hattrib", *attributes, path], capture_output=True, text=True)
                    if tagged.returncode:
                        raise SystemExit(f"{name}: {path}: {tagged.stderr.strip()}")
                free = subprocess.run(["hvol"], check=True, capture_output=True, text=True).stdout.strip().splitlines()
            finally:
                subprocess.run(["humount"], capture_output=True)
            blocks = raw.read_bytes()
            if raw_images:
                image = out / f"Verity {disk.number:02d} of {count:02d}.dsk"
                image.write_bytes(blocks)
            else:
                image = out / f"Verity {disk.number} of {count}.image"
                image.write_bytes(diskcopy42(blocks, name))
            images.append(image)
            print(f"{image.name}: {len(disk.files)} files; {free[-1] if free else ''}", flush=True)
    return images


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--app", type=Path, required=True, help="the app, MacBinary (VerityClassic.bin)")
    parser.add_argument("--installer", type=Path, required=True, help="VerityInstaller.bin (MacBinary)")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--data", type=Path, help="the data folder to install")
    mode.add_argument("--app-only", action="store_true", help="upgrade an existing installation without any data")
    parser.add_argument("--preload", choices=("large", "off"), default=os.environ.get("VERITY_SE_PRELOAD", "large"),
                        help="include maps and PUBs >= 8 KiB (default: VERITY_SE_PRELOAD or large)")
    parser.add_argument("--readme", type=Path, required=True, help="a plain-text READ ME for disk 1")
    parser.add_argument("--settings", type=Path, default=SE_SETTINGS,
                        help="Verity Settings template for a full install")
    parser.add_argument("--raw", action="store_true", help="write raw 800K HFS .dsk images instead of DiskCopy 4.2")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if args.preload not in ("large", "off"):
        parser.error("VERITY_SE_PRELOAD must be large or off")
    if not args.app_only:
        try:
            require_audio(args.data)
        except ValueError as error:
            parser.error(str(error))
    disks = plan(args.app.read_bytes(), args.installer, args.readme, args.data, args.settings,
                 preload=args.preload, app_only=args.app_only)
    build(disks, args.out, args.raw)
    total = args.app.stat().st_size
    if not args.app_only:
        total += sum(p.stat().st_size for p in payload_files(args.data, args.preload))
    print(f"{len(disks)} disks for {total} bytes of app and data")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
