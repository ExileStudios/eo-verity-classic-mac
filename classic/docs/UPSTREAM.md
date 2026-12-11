# Suggested upstream changes

EO Verity Classic Mac does not edit EO Verity's own files. Fixes that would make Verity's code portable to the classic Mac, and
are right on every platform, are suggested here for upstream instead.

## 1. Gfx_alpha.cpp: pixel pairs read as `int`

`client/game/Gfx_alpha.cpp` (lines 163-189, 241-267, 346, 383 at 9377a49) reads and writes two 16-bit 5-5-5
pixels at once through `*(int *)source` and `*(int *)dest`, blends both in one register (the `0x1F001F` masks),
then keeps one pixel with `& 0xFFFF` or `& 0xFFFF0000`. Which pixel is the low half depends on the byte order: on a
little-endian machine the first pixel is the low 16 bits, on a big-endian one (68000, PowerPC) it is the high 16
bits. So on a big-endian machine the blend writes the wrong pixel of each pair. The `int` access is also unaligned
whenever the pointer is on an odd pixel, which a 68000 traps on.

Suggested change: read and write each pixel as `unsigned short` (`*(unsigned short *)p`), one at a time. The result
is the same on little-endian machines, and right on big-endian ones.

The 1-bit SE build does not reach this code (it has no 16-bit surfaces); a colour PowerPC build would.
