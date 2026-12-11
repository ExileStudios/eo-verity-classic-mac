#!/usr/bin/env python3
"""The small-memory build as a set of 800K disks, for a Mac whose only way in is an 800K floppy (or a floppy emulator
that takes 800K images): DiskCopy 4.2 images "Verity 1 of N" ... "Verity N of N".

  disk 1     Verity Installer (mac/installer/Installer.c), the READ ME, the Verity Settings file (--settings), and
             the first part of the app
  then       the rest of the app as VerityClassic.part2, .part3, ... (one MacBinary file cut in pieces), then the
             data folder spread over folders "Verity Data 1", "Verity Data 2", ... in disk order. A data file larger
             than the room left is cut into name.vpart1, .vpart2, ... on the disks that follow.

The player copies everything from every disk into one folder on the hard disk (no two disks share a name, so the
Finder never merges folders) and opens Verity Installer there: it joins the app and the large files and moves the
data into "data" (Installer.c).

Runs where hfsutils (hformat, hcopy, hattrib) are: Linux, or the Retro68 / mac68k-matrix containers.

    python3 se_diskset.py --app VerityClassic.bin --installer VerityInstaller.bin --data DATA_FOLDER \
        --readme README.txt [--settings "Verity Settings.txt"] --out OUT_FOLDER

Nothing here is Apple's: the disks hold no System. The game data is the user's own; the disks it writes are too.
"""

from __future__ import annotations

import argparse
import os
import struct
import subprocess
import tempfile
from pathlib import Path

DISK_BYTES = 819200  # an 800K disk: 1600 blocks of 512 bytes
ALLOCATION = 512     # hformat's allocation block on an 800K volume
FILE_COST = 512      # a catalog entry and its share of the B-tree, a cautious figure per file or folder
FREE_AT_START = 803840 - 16 * 1024  # hformat leaves 803,840 bytes free on an 800K volume; less a margin


def cost(size: int) -> int:
    return -(-size // ALLOCATION) * ALLOCATION + FILE_COST


class Disk:
    def __init__(self, number: int) -> None:
        self.number = number
        self.room = FREE_AT_START
        self.files: list[tuple[str, bytes | Path, str]] = []  # (HFS path, contents or a MacBinary file, mode)
        self.folders: set[str] = set()

    def add(self, path: str, contents: bytes | Path, mode: str, size: int) -> None:
        for depth in range(1, path.count(":")):
            folder = ":".join(path.split(":")[:depth + 1])
            if folder not in self.folders:
                self.folders.add(folder)
                self.room -= FILE_COST
        self.files.append((path, contents, mode))
        self.room -= cost(size)


CHUNK = 32 * 1024  # Installer.c's kChunk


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


def plan(app: bytes, installer: Path, readme: Path, data: Path, settings: Path | None = None) -> list[Disk]:
    disks = [Disk(1)]
    first = disks[0]
    first.add(":Verity Installer", installer, "m", installer.stat().st_size)
    first.add(":READ ME", readme, "t", readme.stat().st_size)
    if settings is not None:
        # The player's settings file: it stays where the disks are copied, beside the app the installer makes.
        first.add(":Verity Settings", settings, "t", settings.stat().st_size)

    def fresh() -> Disk:
        disks.append(Disk(len(disks) + 1))
        return disks[-1]

    # The app, compressed: parts fill each disk in turn.
    stream = lz4c(app)
    part = 0
    position = 0
    while position < len(stream):
        disk = disks[-1] if disks[-1].room >= 8 * 1024 else fresh()
        part += 1
        size = min(len(stream) - position, disk.room - FILE_COST - ALLOCATION)
        disk.add(f":VerityClassic.part{part}", stream[position:position + size], "r", size)
        position += size
    # The data: each file compressed where that saves a tenth or more (the installer expands it), largest first, on
    # the first disk with room (first fit); one larger than a disk is cut across fresh disks.
    entries = []
    for path in sorted(p for p in data.rglob("*") if p.is_file() and not p.name.startswith(".")):
        raw = path.read_bytes()
        packed = lz4c(raw) if len(raw) > 4096 else raw
        entries.append((path.relative_to(data).as_posix().replace("/", ":"),
                        packed if len(packed) <= 0.9 * len(raw) else raw))
    entries.sort(key=lambda entry: -len(entry[1]))
    folder_cost = 3 * FILE_COST
    for relative, contents in entries:
        need = cost(len(contents)) + folder_cost
        disk = next((d for d in disks if d.room >= need), None)
        if disk is None and need <= FREE_AT_START:
            disk = fresh()
        if disk is not None:
            disk.add(f":Verity Data {disk.number}:{relative}", contents, "r", len(contents))
            continue
        piece = 0
        position = 0
        while position < len(contents):
            disk = disks[-1] if disks[-1].room >= 32 * 1024 else fresh()
            piece += 1
            size = min(len(contents) - position, disk.room - folder_cost - FILE_COST - ALLOCATION)
            disk.add(f":Verity Data {disk.number}:{relative}.vpart{piece}", contents[position:position + size], "r",
                     size)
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


def build(disks: list[Disk], out: Path) -> list[Path]:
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
                    copied = subprocess.run(["hcopy", f"-{mode}", source, path], capture_output=True, text=True)
                    if copied.returncode:
                        raise SystemExit(f"{name}: {path}: {copied.stderr.strip()}")
                free = subprocess.run(["hvol"], check=True, capture_output=True, text=True).stdout.strip().splitlines()
            finally:
                subprocess.run(["humount"], capture_output=True)
            image = out / f"Verity {disk.number} of {count}.image"
            image.write_bytes(diskcopy42(raw.read_bytes(), name))
            images.append(image)
            print(f"{image.name}: {len(disk.files)} files; {free[-1] if free else ''}", flush=True)
    return images


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--app", type=Path, required=True, help="the app, MacBinary (VerityClassic.bin)")
    parser.add_argument("--installer", type=Path, required=True, help="VerityInstaller.bin (MacBinary)")
    parser.add_argument("--data", type=Path, required=True, help="the data folder to install")
    parser.add_argument("--readme", type=Path, required=True, help="a plain-text READ ME for disk 1")
    parser.add_argument("--settings", type=Path, help="a Verity Settings text file for disk 1 (docs/HARDWARE.md)")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    disks = plan(args.app.read_bytes(), args.installer, args.readme, args.data, args.settings)
    build(disks, args.out)
    total = sum(os.path.getsize(p) for p in args.data.rglob("*") if p.is_file()) + args.app.stat().st_size
    print(f"{len(disks)} disks for {total} bytes of app and data")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
