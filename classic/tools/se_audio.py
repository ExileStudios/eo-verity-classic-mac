#!/usr/bin/env python3
"""Stage original MIDI and either original or compact PCM WAV for the SE disk set."""

import argparse
import io
import sys
import wave
from array import array
from pathlib import Path

from se_diskset import ASSET_HEADER, AUDIO_FOLDERS, cost, lz4c


def compact_wave(raw: bytes) -> bytes:
    with wave.open(io.BytesIO(raw)) as source:
        channels = source.getnchannels()
        width = source.getsampwidth()
        rate = source.getframerate()
        frames = source.getnframes()
        pcm = source.readframes(frames)
    if channels not in (1, 2) or width not in (1, 2) or frames == 0 or len(pcm) != frames * channels * width:
        raise ValueError("expected complete 8- or 16-bit mono or stereo PCM")

    rate_out = min(rate, 11025)
    if width == 1 and channels == 1 and rate_out == rate:
        return raw
    if width == 2:
        samples = array("h")
        samples.frombytes(pcm)
        if sys.byteorder == "big":
            samples.byteswap()
    else:
        samples = array("h", ((sample - 128) << 8 for sample in pcm))

    # Average the source frames covered by each output sample before reducing to 8 bits.
    result = bytearray()
    first = 0
    count = (frames * rate_out + rate - 1) // rate
    for i in range(1, count + 1):
        last = min(frames, i * rate // rate_out)
        length = (last - first) * channels
        average = sum(samples[first * channels:last * channels]) // length
        result.append((average + 32768) >> 8)
        first = last

    output = io.BytesIO()
    with wave.open(output, "wb") as target:
        target.setparams((1, 1, rate_out, len(result), "NONE", "not compressed"))
        target.writeframes(result)
    return output.getvalue()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--from", dest="source", required=True, type=Path, help="your own 0.0.28 client folder")
    parser.add_argument("--out", type=Path, help="staged data folder for se_diskset.py; omit to measure only")
    parser.add_argument("--compact-wav", action="store_true", help="use 8-bit mono WAV at up to 11025 Hz")
    args = parser.parse_args()
    source = args.source.resolve()
    out = args.out.resolve() if args.out else None
    if out and (out.is_relative_to(source) or any((out / folder).exists() for folder, _ in AUDIO_FOLDERS)):
        parser.error("--out must be outside the original and must not already contain sfx, mfx or jbox")

    staged = []
    for folder, suffix in AUDIO_FOLDERS:
        paths = sorted(path for path in (source / folder).glob("*") if path.suffix.lower() == suffix and path.is_file())
        if not paths:
            parser.error(f"no {suffix} files in {source / folder}")
        unpacked = packed = 0
        for path in paths:
            raw = path.read_bytes()
            if suffix == ".wav" and args.compact_wav:
                try:
                    raw = compact_wave(raw)
                except (ValueError, wave.Error) as error:
                    raise SystemExit(f"{path}: {error}") from error
            unpacked += len(raw)
            packed += cost(ASSET_HEADER.size + min(len(lz4c(raw)), len(raw)))
            if out:
                staged.append((out / folder / path.name, raw))
        print(f"{folder}: {len(paths)} files, {unpacked:,} bytes installed, {packed:,} bytes on floppies")

    for path, contents in staged:
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open("xb") as target:
            target.write(contents)


if __name__ == "__main__":
    main()
