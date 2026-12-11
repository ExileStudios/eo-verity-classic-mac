#!/usr/bin/env python3
"""Measure and convert the game's graphics libraries for a 1-bit, 512 x 342 Macintosh.

An .egf graphics library is a resource-only PE file whose RT_BITMAP resources are Windows DIBs. This tool reads them
with the standard library only, and

  measure  reports, per library, how many bitmaps it holds, their pixels, and what they would cost as 1-bit image plus
           1-bit mask (raw and deflated), which is the memory and disk budget of a classic Mac client;
  sizes    lists the most common bitmap sizes of one library; or
  pack     turns every library into a data pack (pack_library) for the small-memory build: each bitmap as
           Atkinson-dithered image and mask planes (pure black is transparent, as the original draws its
           sprites), PackBits-compressed a row at a time, as the Toolbox's UnpackBits reads them. The game's
           interface (FLAT_LIBRARIES) is cut at one luminance instead: its panels are mid-tone fills under black
           text, which a dither turns into a grey checkerboard the text is lost in.

The game data is the user's own; nothing this tool writes from it belongs in the repository.
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path

RT_BITMAP = 2

# The libraries drawn as flat 1-bit art: gfx001, the menus' boxes, fields and buttons, and gfx002, the game's panels,
# bars and buttons. Their fills (luminance 140-250) become white, their outlines, shadows and dark bars black, so the
# text the game draws on them stays legible. A bitmap with at least the library's colour count is an illustration and is
# still dithered: in gfx001 the title's backgrounds and characters and the character screen's portraits (848 to 3900
# colours; its boxes and buttons have 700 at most), in gfx002 one 9343-colour picture (its panels have 1160 at most).
FLAT_LIBRARIES = {"gfx001": 800, "gfx002": 2000}
FLAT_CUT = 110
# The panel's backgrounds (485 x 119: news, chat, inventory and the other tabs) are a darker brown (luminance 94 to
# 108) under the game's black text: cut lower, their fill is white and their lines and the text black.
PANEL_SIZE = (485, 119)
PANEL_CUT = 80
# The dialogs' wood boxes (dialog()): a lighter wood frame around darker panels that hold the game's light text. A
# plain cut turns the frame's grain into speckle and, below the cut, makes the whole box black. These are cut by
# region instead: the frame (its luminance averaged over a small square at least the library's value) is a white fill
# with its rules black, the panels black with their light rules white. gfx001's message boxes (the menus') also have
# a dark rule rectangle whose inside, title strip and text area alike, is all black under the light title and text.
# Per library: (the frame's least average luminance, whether to look for the rule rectangle, the bitmaps).
DIALOGS = {
    "gfx001": (100, True, {118, 123, 125}),
    "gfx002": (58, False, {133, 149, 150, 151, 152, 154, 156, 159, 160, 161, 164, 166, 167, 169}),
}
# The menus' wood buttons (plate()): a flat cut keeps the light streaks of the wood's grain as dashes across a black
# plate. These are cut by colour instead: the lettering is a pale cream (blue at least PLATE_LETTER_BLUE), the screws
# grey, the wood brown. Per library, the sheets and where each one's hover look starts (None: no hover look): the
# title's buttons (four, then their four hover looks), the Create/Cancel/Connect/Password sheet and the sheet of the
# slots' and the dialogs' buttons (Connect to Progress), each a column of buttons, then a column of their hover looks.
PLATES = {
    "gfx001": {103: None, 104: None, 105: None, 106: None, 107: 0, 108: 0, 109: 0, 110: 0, 114: 120, 115: 91},
}
# The character sprites (sprite()): the bodies, the paperdoll's hair, armour, boots, hats, weapons and shields, and
# the NPCs. Dithered as pictures, their dark colours (most hair, leather, dark cloth) went solid black: the hair was a
# black blob with no strands or face, and a dark sprite sank into the dithered ground.
# Per library: the darkest tone kept off black (below it: black, the outlines and shadows) and the lightest kept off
# white (above it: white, skin and light cloth); between, a pattern by how light. The hair is drawn in dark tones
# (its fill at luminance 70 to 80, its strands' shading 60, its outline 30): its own levels make the fill a half tone
# with darker strands, so it reads as hair beside the white face and the ground's pattern.
SPRITE_LEVELS = (40, 175)
SPRITE_LIBRARIES = {
    "gfx008": SPRITE_LEVELS, "gfx009": (30, 140), "gfx010": (30, 140), "gfx011": SPRITE_LEVELS,
    "gfx012": SPRITE_LEVELS, "gfx013": SPRITE_LEVELS, "gfx014": SPRITE_LEVELS, "gfx015": SPRITE_LEVELS,
    "gfx016": SPRITE_LEVELS, "gfx017": SPRITE_LEVELS, "gfx018": SPRITE_LEVELS, "gfx019": SPRITE_LEVELS,
    "gfx020": SPRITE_LEVELS, "gfx021": SPRITE_LEVELS,
}
BAYER4 = ((0, 8, 2, 10), (12, 4, 14, 6), (3, 11, 1, 9), (15, 7, 13, 5))
PLATE_DARK = 50  # darker than this: an outline
PLATE_LETTER = 150
PLATE_LETTER_BLUE = 100
PLATE_HOVER_BLUE = 120  # the hover look's lettering is paler, inside a glow that is the plate's
PLATE_SCREW = 90
PLATE_GREY = 30  # at most this between the channels: grey
DIALOG_RADIUS = 3  # the averaging square's half side
DIALOG_RULE = 40  # darker than this: a rule, black
DIALOG_WALL = 65  # darker than this: part of a rule rectangle
DIALOG_LIFT = 45  # lighter than the frame's average by this: the frame's lettering, black on the white fill
DIALOG_DETAIL = 150  # inside a rule rectangle, lighter than this is black
DIALOG_EDGE = 8  # a rule rectangle lies at least this far inside the bitmap


class EgfError(Exception):
    """The file is not a graphics library this tool understands."""


@dataclass(frozen=True)
class Dib:
    """A decoded bitmap: width, height and one (r, g, b) tuple per pixel, top row first."""

    width: int
    height: int
    pixels: list[tuple[int, int, int]]


def _u16(data: bytes, offset: int) -> int:
    return struct.unpack_from("<H", data, offset)[0]


def _u32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def bitmap_resources(egf: bytes) -> dict[int, bytes]:
    """Every numbered RT_BITMAP resource of the library (first language of each), by resource id."""
    if egf[:2] != b"MZ":
        raise EgfError("not a PE file (no MZ header)")
    pe = _u32(egf, 0x3C)
    if egf[pe:pe + 4] != b"PE\0\0":
        raise EgfError("not a PE file (no PE signature)")
    section_count = _u16(egf, pe + 6)
    optional_size = _u16(egf, pe + 20)
    optional = pe + 24
    magic = _u16(egf, optional)
    directories = optional + (96 if magic == 0x10B else 112)
    resource_rva = _u32(egf, directories + 2 * 8)
    sections = []
    table = optional + optional_size
    for index in range(section_count):
        entry = table + index * 40
        virtual_size, virtual_address, raw_size, raw_offset = struct.unpack_from("<IIII", egf, entry + 8)
        sections.append((virtual_address, max(virtual_size, raw_size), raw_offset))

    def file_offset(rva: int) -> int:
        for virtual_address, size, raw_offset in sections:
            if virtual_address <= rva < virtual_address + size:
                return rva - virtual_address + raw_offset
        raise EgfError(f"RVA {rva:#x} lies in no section")

    root = file_offset(resource_rva)

    def entries(directory: int) -> list[tuple[int, int]]:
        named, numbered = _u16(egf, directory + 12), _u16(egf, directory + 14)
        result = []
        for index in range(named + numbered):
            name, target = struct.unpack_from("<II", egf, directory + 16 + index * 8)
            result.append((name, target))
        return result

    bitmaps: dict[int, bytes] = {}
    for type_name, type_target in entries(root):
        if type_name & 0x80000000 or type_name != RT_BITMAP:
            continue
        for item_name, item_target in entries(root + (type_target & 0x7FFFFFFF)):
            if item_name & 0x80000000 or not item_target & 0x80000000:
                continue
            languages = entries(root + (item_target & 0x7FFFFFFF))
            if not languages:
                continue
            data_entry = root + (languages[0][1] & 0x7FFFFFFF)
            data_rva, data_size = struct.unpack_from("<II", egf, data_entry)
            start = file_offset(data_rva)
            bitmaps.setdefault(item_name, egf[start:start + data_size])
    return bitmaps


def dib_size(dib: bytes) -> tuple[int, int, int]:
    """Width, height and bits per pixel of a DIB, read from its header alone."""
    header_size = _u32(dib, 0)
    if header_size == 12:
        width, height, _, bpp = struct.unpack_from("<HHHH", dib, 4)
        return width, height, bpp
    width, height = struct.unpack_from("<ii", dib, 4)
    return width, abs(height), _u16(dib, 14)


def decode_dib(dib: bytes) -> Dib:
    """The pixels of an uncompressed DIB: 1, 4, 8, 16 (5-5-5 or bit fields), 24 or 32 bits per pixel."""
    header_size = _u32(dib, 0)
    if header_size == 12:
        raise EgfError("OS/2 bitmap headers are not supported")
    width, height = struct.unpack_from("<ii", dib, 4)
    bpp = _u16(dib, 14)
    compression = _u32(dib, 16)
    colors_used = _u32(dib, 32)
    top_down = height < 0
    height = abs(height)
    offset = header_size
    masks = (0x7C00, 0x03E0, 0x001F) if bpp == 16 else (0xFF0000, 0x00FF00, 0x0000FF)
    if compression == 3:
        masks = struct.unpack_from("<III", dib, offset) if header_size == 40 else struct.unpack_from("<III", dib, 40)
        if header_size == 40:
            offset += 12
    elif compression != 0:
        raise EgfError(f"compressed DIBs (compression {compression}) are not supported")
    palette: list[tuple[int, int, int]] = []
    if bpp <= 8:
        count = colors_used or (1 << bpp)
        for index in range(count):
            blue, green, red, _ = struct.unpack_from("<BBBB", dib, offset + index * 4)
            palette.append((red, green, blue))
        offset += count * 4
    stride = ((width * bpp + 31) // 32) * 4

    def channel(value: int, mask: int) -> int:
        if not mask:
            return 0
        shift = (mask & -mask).bit_length() - 1
        top = mask >> shift
        return ((value & mask) >> shift) * 255 // top

    pixels: list[tuple[int, int, int]] = [(0, 0, 0)] * (width * height)
    for row in range(height):
        source_row = row if top_down else height - 1 - row
        base = offset + source_row * stride
        for column in range(width):
            if bpp == 24:
                blue, green, red = dib[base + column * 3:base + column * 3 + 3]
                pixel = (red, green, blue)
            elif bpp == 32:
                value = _u32(dib, base + column * 4)
                pixel = (channel(value, masks[0]), channel(value, masks[1]), channel(value, masks[2]))
            elif bpp == 16:
                value = _u16(dib, base + column * 2)
                pixel = (channel(value, masks[0]), channel(value, masks[1]), channel(value, masks[2]))
            else:
                bit = column * bpp
                byte = dib[base + bit // 8]
                index = (byte >> (8 - bpp - bit % 8)) & ((1 << bpp) - 1)
                pixel = palette[index] if index < len(palette) else (0, 0, 0)
            pixels[row * width + column] = pixel
    return Dib(width, height, pixels)


def row_bytes(width: int) -> int:
    """QuickDraw's rowBytes for a 1-bit row: whole bytes, rounded up to an even count."""
    return ((width + 15) // 16) * 2


def atkinson(dib: Dib, gamma: float) -> tuple[bytearray, bytearray]:
    """Dither the bitmap to 1 bit (Atkinson) and mask its colour key; both packed as QuickDraw rows."""
    width, height = dib.width, dib.height
    stride = row_bytes(width)
    luminance = []
    for red, green, blue in dib.pixels:
        linear = (0.299 * red + 0.587 * green + 0.114 * blue) / 255.0
        luminance.append(255.0 * (linear ** gamma))
    image = bytearray(stride * height)
    mask = bytearray(stride * height)
    spread = ((1, 0), (2, 0), (-1, 1), (0, 1), (1, 1), (0, 2))
    for y in range(height):
        for x in range(width):
            index = y * width + x
            opaque = dib.pixels[index] != (0, 0, 0)
            old = luminance[index]
            new = 255.0 if old >= 128.0 else 0.0
            error = (old - new) / 8.0
            byte, bit = y * stride + x // 8, 0x80 >> (x % 8)
            if opaque:
                mask[byte] |= bit
                if new == 0.0:
                    image[byte] |= bit
                for dx, dy in spread:
                    nx, ny = x + dx, y + dy
                    if 0 <= nx < width and ny < height:
                        luminance[ny * width + nx] += error
    return image, mask


def sprite(dib: Dib, levels: tuple[int, int] = SPRITE_LEVELS) -> tuple[bytearray, bytearray]:
    """A character sprite at 1 bit (SPRITE_LIBRARIES): its edge black, so it stands off the dithered ground, and its
    inside's tones spread between its levels (SPRITE_LIBRARIES) and ordered-dithered (Bayer 4 x 4), so
    dark hair, armour and clothes keep their
    shading and highlights instead of going solid black, and a frame's pattern does not shimmer from frame to frame as
    an error diffusion's does."""
    width, height = dib.width, dib.height
    stride = row_bytes(width)
    image = bytearray(stride * height)
    mask = bytearray(stride * height)
    clear = [pixel == (0, 0, 0) for pixel in dib.pixels]
    black, white = levels
    for y in range(height):
        for x in range(width):
            index = y * width + x
            if clear[index]:
                continue
            byte, bit = y * stride + x // 8, 0x80 >> (x % 8)
            mask[byte] |= bit
            edge = any(not (0 <= x + dx < width and 0 <= y + dy < height) or clear[(y + dy) * width + x + dx]
                       for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)))
            red, green, blue = dib.pixels[index]
            lum = (0.299 * red + 0.587 * green + 0.114 * blue - black) * 255.0 / (white - black)
            if edge or lum < (BAYER4[y % 4][x % 4] + 0.5) * 16.0:
                image[byte] |= bit
    return image, mask


def flat(dib: Dib, cut: int) -> tuple[bytearray, bytearray]:
    """The bitmap at 1 bit without a dither: black below luminance `cut`, white from it; the mask as atkinson's."""
    width, height = dib.width, dib.height
    stride = row_bytes(width)
    image = bytearray(stride * height)
    mask = bytearray(stride * height)
    for y in range(height):
        for x in range(width):
            red, green, blue = dib.pixels[y * width + x]
            if (red, green, blue) == (0, 0, 0):
                continue
            byte, bit = y * stride + x // 8, 0x80 >> (x % 8)
            mask[byte] |= bit
            if 0.299 * red + 0.587 * green + 0.114 * blue < cut:
                image[byte] |= bit
    return image, mask


def dialog(dib: Dib, cut: int, boxed: bool) -> tuple[bytearray, bytearray]:
    """A wood dialog box at 1 bit, cut by region (DIALOGS). boxed: its inside a dark rule rectangle is all black."""
    width, height = dib.width, dib.height
    lum = [0.299 * r + 0.587 * g + 0.114 * b for r, g, b in dib.pixels]
    # Summed-area tables of the luminance and count of the pixels that are not rules.
    sums = [[0.0] * (width + 1) for _ in range(height + 1)]
    counts = [[0] * (width + 1) for _ in range(height + 1)]
    for y in range(height):
        run, count = 0.0, 0
        for x in range(width):
            if lum[y * width + x] >= DIALOG_RULE:
                run += lum[y * width + x]
                count += 1
            sums[y + 1][x + 1] = sums[y][x + 1] + run
            counts[y + 1][x + 1] = counts[y][x + 1] + count

    def average(x: int, y: int) -> float:
        x0, y0 = max(0, x - DIALOG_RADIUS), max(0, y - DIALOG_RADIUS)
        x1, y1 = min(width, x + DIALOG_RADIUS + 1), min(height, y + DIALOG_RADIUS + 1)
        count = counts[y1][x1] - counts[y0][x1] - counts[y1][x0] + counts[y0][x0]
        return (sums[y1][x1] - sums[y0][x1] - sums[y1][x0] + sums[y0][x0]) / max(1, count)

    box = None
    if boxed:
        span_x, span_y = range(width // 8, width - width // 8), range(height // 8, height - height // 8)
        rows = [y for y in range(DIALOG_EDGE, height - DIALOG_EDGE)
                if sum(lum[y * width + x] < DIALOG_WALL for x in span_x) >= 0.9 * len(span_x)]
        cols = [x for x in range(DIALOG_EDGE, width - DIALOG_EDGE)
                if sum(lum[y * width + x] < DIALOG_WALL for y in span_y) >= 0.9 * len(span_y)]
        if len(rows) >= 2 and len(cols) >= 2:
            box = (min(cols), min(rows), max(cols), max(rows))
    stride = row_bytes(width)
    image = bytearray(stride * height)
    mask = bytearray(stride * height)
    for y in range(height):
        for x in range(width):
            i = y * width + x
            if dib.pixels[i] == (0, 0, 0):
                continue
            byte, bit = y * stride + x // 8, 0x80 >> (x % 8)
            mask[byte] |= bit
            if box and box[0] < x < box[2] and box[1] < y < box[3]:
                dark = lum[i] < DIALOG_DETAIL
            elif lum[i] < DIALOG_RULE:
                dark = True
            else:
                mean = average(x, y)
                dark = lum[i] >= mean + DIALOG_LIFT if mean >= cut else lum[i] < FLAT_CUT
            if dark:
                image[byte] |= bit
    return image, mask


def plate(dib: Dib, hover_from: int | None) -> tuple[bytearray, bytearray]:
    """A sheet of wood buttons at 1 bit (PLATES): a black plate inside a white rule, the lettering and the screws'
    faces white, the wood's grain gone. Where the sheet holds the buttons' hover look (x from hover_from), the plate is
    inverted, white with black lettering, inside the same black outline."""
    width, height = dib.width, dib.height
    lum = [0.299 * r + 0.587 * g + 0.114 * b for r, g, b in dib.pixels]
    clear = [pixel == (0, 0, 0) for pixel in dib.pixels]

    def outline(x: int, y: int) -> bool:
        """A pixel of a plate's outer outline: dark, and beside a clear pixel or the bitmap's edge."""
        if lum[y * width + x] >= PLATE_DARK:
            return False
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if not (0 <= nx < width and 0 <= ny < height) or clear[ny * width + nx]:
                return True
        return False

    edge = [not clear[i] and outline(i % width, i // width) for i in range(width * height)]
    stride = row_bytes(width)
    image = bytearray(stride * height)
    mask = bytearray(stride * height)
    for y in range(height):
        for x in range(width):
            i = y * width + x
            if clear[i]:
                continue
            byte, bit = y * stride + x // 8, 0x80 >> (x % 8)
            mask[byte] |= bit
            red, green, blue = dib.pixels[i]
            if edge[i]:
                dark = True
            elif any(edge[ny * width + nx] for nx in range(max(0, x - 1), min(width, x + 2))
                     for ny in range(max(0, y - 1), min(height, y + 2))) and lum[i] >= PLATE_DARK:
                dark = False  # the rule just inside the outline
            elif lum[i] >= PLATE_LETTER and (blue >= PLATE_LETTER_BLUE if hover_from is None or x < hover_from
                                             else blue >= PLATE_HOVER_BLUE):
                dark = False  # the lettering's pale fill
            elif lum[i] >= PLATE_SCREW and max(red, green, blue) - min(red, green, blue) <= PLATE_GREY:
                dark = False  # a screw's grey face
            else:
                dark = True
            if hover_from is not None and x >= hover_from and not edge[i]:
                dark = not dark
            if dark:
                image[byte] |= bit
    return image, mask


def measure(gfx: Path, sample: int) -> int:
    """Per library: bitmaps, pixels, file bytes, raw 1-bit image+mask bytes, and their deflated size.

    The deflated size is measured, not guessed: every `sample`-th bitmap is dithered and deflated, and the library's
    raw size is scaled by the ratio those achieved.
    """
    print(f"{'library':10} {'bitmaps':>8} {'pixels':>12} {'file bytes':>12} {'1-bit+mask':>12} {'deflated':>10}")
    totals = [0, 0, 0, 0, 0]
    for library in sorted(gfx.glob("gfx*.egf")):
        data = library.read_bytes()
        if not data:
            continue
        resources = bitmap_resources(data)
        pixels = packed = sampled_raw = sampled_deflated = 0
        for position, dib in enumerate(resources.values()):
            width, height, _ = dib_size(dib)
            pixels += width * height
            packed += 2 * row_bytes(width) * height
            if position % sample == 0:
                image, mask = atkinson(decode_dib(dib), 0.8)
                sampled_raw += len(image) + len(mask)
                sampled_deflated += len(zlib.compress(bytes(image + mask), 9))
        deflated = packed * sampled_deflated // sampled_raw if sampled_raw else 0
        print(f"{library.name:10} {len(resources):8} {pixels:12} {len(data):12} {packed:12} {deflated:10}")
        for slot, value in enumerate((len(resources), pixels, len(data), packed, deflated)):
            totals[slot] += value
    print(f"{'total':10} {totals[0]:8} {totals[1]:12} {totals[2]:12} {totals[3]:12} {totals[4]:10}")
    print("1-bit+mask: image and mask planes as QuickDraw rows;"
          f" deflated: zlib -9, ratio from every {sample}th bitmap.")
    return 0


def packbits(data: bytes) -> bytes:
    """Apple's PackBits, as the Toolbox's UnpackBits reads it: a count byte n, then n + 1 literal bytes (n 0..127)
    or one byte repeated 1 - n times (n -1..-127, stored as 255..129)."""
    out = bytearray()
    i = 0
    while i < len(data):
        run = 1
        while i + run < len(data) and run < 128 and data[i + run] == data[i]:
            run += 1
        if run >= 2:
            out += bytes((257 - run, data[i]))
            i += run
            continue
        start = i
        while i < len(data) and i - start < 128:
            if i + 1 < len(data) and data[i + 1] == data[i]:
                break
            i += 1
        out.append(i - start - 1)
        out += data[start:i]
    return bytes(out)


def pack_library(egf: bytes, flat_below: int = 0, dialogs: tuple[int, bool, set[int]] = (0, False, set()),
                 plates: dict[int, int | None] | None = None, sprites: tuple[int, int] | None = None) -> bytes:
    """One library as a Mac data pack (flat_below, dialogs, plates and sprites: the library's FLAT_LIBRARIES,
    DIALOGS, PLATES and SPRITE_LIBRARIES entries),
    every field big-endian:

    'E1PK', count (2), then per bitmap: id (2), width (2), height (2), offset (4), length (4), then the bitmaps, each
    its image rows then its mask rows, every row PackBits-compressed on its own (UnpackBits works a row at a time).
    """
    resources = bitmap_resources(egf)
    index = bytearray()
    body = bytearray()
    for resource, dib in sorted(resources.items()):
        bitmap = decode_dib(dib)
        if plates and resource in plates:
            image, mask = plate(bitmap, plates[resource])
        elif resource in dialogs[2]:
            image, mask = dialog(bitmap, dialogs[0], dialogs[1])
        elif len(set(bitmap.pixels)) < flat_below:
            cut = PANEL_CUT if (bitmap.width, bitmap.height) == PANEL_SIZE else FLAT_CUT
            image, mask = flat(bitmap, cut)
        elif sprites:
            image, mask = sprite(bitmap, sprites)
        else:
            image, mask = atkinson(bitmap, 0.8)
        stride = row_bytes(bitmap.width)
        start = len(body)
        for plane in (image, mask):
            for row in range(bitmap.height):
                body += packbits(bytes(plane[row * stride:(row + 1) * stride]))
        index += struct.pack(">HHHII", resource & 0xFFFF, bitmap.width, bitmap.height, start, len(body) - start)
    header_size = 6 + len(index)
    fixed = bytearray()
    for position in range(0, len(index), 14):
        resource, width, height, offset, length = struct.unpack_from(">HHHII", index, position)
        fixed += struct.pack(">HHHII", resource, width, height, offset + header_size, length)
    return b"E1PK" + struct.pack(">H", len(resources)) + bytes(fixed) + bytes(body)


def _pack_file(library: Path, out: Path) -> tuple[str, int, int]:
    data = library.read_bytes()
    dialogs = DIALOGS.get(library.stem, (0, False, set()))
    plates = PLATES.get(library.stem)
    sprites = SPRITE_LIBRARIES.get(library.stem)
    pack = pack_library(data, FLAT_LIBRARIES.get(library.stem, 0), dialogs, plates, sprites) if data else b""
    if pack:
        (out / (library.stem + ".e1p")).write_bytes(pack)
    return library.name, len(data), len(pack)


def build_packs(gfx: Path, out: Path, disk_bytes: int, jobs: int) -> int:
    """Writes every library's pack and reports the sizes and how many disks of disk_bytes they need."""
    from concurrent.futures import ProcessPoolExecutor

    out.mkdir(parents=True, exist_ok=True)
    total = 0
    disks: list[int] = []
    libraries = sorted(gfx.glob("gfx*.egf"))
    with ProcessPoolExecutor(max_workers=jobs) as pool:
        results = list(pool.map(_pack_file, libraries, [out] * len(libraries)))
    for name, source_size, pack_size in results:
        if not pack_size:
            continue
        total += pack_size
        # A pack larger than a disk travels in disk-sized segments (joined again on the hard disk); each segment
        # goes on the first disk with room for it.
        for start in range(0, pack_size, disk_bytes):
            segment = min(disk_bytes, pack_size - start)
            for slot, used in enumerate(disks):
                if used + segment <= disk_bytes:
                    disks[slot] += segment
                    break
            else:
                disks.append(segment)
        print(f"{name:10} {source_size:12} -> {pack_size:10}", flush=True)
    print(f"{'total':10} {'':12}    {total:10}")
    print(f"disks of {disk_bytes} bytes: {len(disks)} (fill: {', '.join(str(used) for used in disks)})")
    return 0


def lz4_block(data: bytes) -> bytes:
    """One LZ4 block (the block format alone), as the Mac's Lz4Decode (mac/src/asset/Lz4.h) reads it: the python
    lz4 package's high-compression mode where it is installed, else a plain greedy encoder (larger, same format)."""
    try:
        import lz4.block  # type: ignore[import-not-found]

        return lz4.block.compress(data, mode="high_compression", compression=12, store_size=False)
    except ImportError:
        pass
    out = bytearray()
    table: dict[bytes, int] = {}
    anchor = i = 0
    limit = len(data) - 12  # the format's last match starts 12 bytes before the end; its last 5 are literals

    def sequence(literals: bytes, match_length: int, offset: int) -> None:
        token_literals = min(len(literals), 15)
        token_match = min(match_length - 4, 15) if match_length else 0
        out.append((token_literals << 4) | token_match)
        if len(literals) >= 15:
            rest = len(literals) - 15
            while rest >= 255:
                out.append(255)
                rest -= 255
            out.append(rest)
        out.extend(literals)
        if match_length:
            out.extend(struct.pack("<H", offset))
            if match_length - 4 >= 15:
                rest = match_length - 4 - 15
                while rest >= 255:
                    out.append(255)
                    rest -= 255
                out.append(rest)

    while i < limit:
        key = data[i:i + 4]
        candidate = table.get(key)
        table[key] = i
        if candidate is None or i - candidate > 65535:
            i += 1
            continue
        length = 4
        while i + length < len(data) - 5 and data[candidate + length] == data[i + length]:
            length += 1
        sequence(data[anchor:i], length, i - candidate)
        i += length
        anchor = i
    sequence(data[anchor:], 0, 0)
    return bytes(out)


def unpackbits_row(data: bytes, position: int, count: int) -> tuple[bytes, int]:
    """One PackBits row of count bytes from data at position: the row and the position after it."""
    out = bytearray()
    while len(out) < count:
        flag = data[position]
        position += 1
        if flag < 128:
            out += data[position:position + flag + 1]
            position += flag + 1
        elif flag > 128:
            out += bytes((data[position],)) * (257 - flag)
            position += 1
    return bytes(out), position


def lz4_pack(pack: bytes) -> bytes:
    """An 'E1PK' pack as an 'E1PZ' one: the same index, each bitmap's image and mask planes as one LZ4 block in place
    of PackBits rows. Per bitmap, so the Mac still reads one bitmap at a time; on the SE's packs this is 4.9 MB in
    place of 10.4 MB, and decoding is a copy loop."""
    if pack[:4] != b"E1PK":
        raise ValueError("not an E1PK pack")
    count = struct.unpack_from(">H", pack, 4)[0]
    header_size = 6 + 14 * count
    entries = []
    body = bytearray()
    for place in range(count):
        resource, width, height, offset, _ = struct.unpack_from(">HHHII", pack, 6 + place * 14)
        stride = row_bytes(width)
        planes = bytearray()
        position = offset
        for _ in range(2 * height):
            row, position = unpackbits_row(pack, position, stride)
            planes += row
        block = lz4_block(bytes(planes))
        entries.append((resource, width, height, header_size + len(body), len(block)))
        body += block
    index = b"".join(struct.pack(">HHHII", *entry) for entry in entries)
    return b"E1PZ" + struct.pack(">H", count) + index + bytes(body)


def lz4_file(data: bytes) -> bytes:
    """A whole file as an 'LZ4F' file: the magic, the decoded size (4 bytes, big-endian), one LZ4 block. The Mac's
    file reads (asset::ReadFile, the font headers) take it as what it holds: the SE's fonts are 2.4 MB, 0.2 MB so."""
    return b"LZ4F" + struct.pack(">I", len(data)) + lz4_block(data)


def compress_folder(source: Path, out: Path, kind: str) -> int:
    """Every .e1p pack (kind "packs") or every file (kind "files") in source, compressed into out."""
    out.mkdir(parents=True, exist_ok=True)
    before = after = 0
    for path in sorted(source.iterdir()):
        if not path.is_file() or path.name.startswith("."):
            continue
        if kind == "packs" and path.suffix != ".e1p":
            continue
        data = path.read_bytes()
        packed = lz4_pack(data) if kind == "packs" else lz4_file(data)
        (out / path.name).write_bytes(packed)
        before += len(data)
        after += len(packed)
        print(f"{path.name:28} {len(data):10} -> {len(packed):10}", flush=True)
    print(f"{'total':28} {before:10} -> {after:10}")
    return 0


def size_census(gfx: Path, library: str) -> int:
    """The bitmap sizes of one library, most common first: shows which library holds the 64 x 32 map tiles."""
    resources = bitmap_resources((gfx / library).read_bytes())
    counts: dict[tuple[int, int], int] = {}
    for dib in resources.values():
        width, height, _ = dib_size(dib)
        counts[(width, height)] = counts.get((width, height), 0) + 1
    for (width, height), count in sorted(counts.items(), key=lambda item: -item[1])[:12]:
        print(f"{width:5} x {height:<5} {count:6}")
    return 0


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    commands = parser.add_subparsers(dest="command", required=True)
    measure_parser = commands.add_parser("measure", help="1-bit sizes of every library in a gfx folder")
    measure_parser.add_argument("gfx", type=Path)
    measure_parser.add_argument("--sample", type=int, default=25, help="dither every Nth bitmap for the ratio")
    census_parser = commands.add_parser("sizes", help="the most common bitmap sizes of one library")
    census_parser.add_argument("gfx", type=Path)
    census_parser.add_argument("library")
    pack_parser = commands.add_parser("pack", help="every library as a PackBits data pack, sized for 800K disks")
    pack_parser.add_argument("gfx", type=Path)
    pack_parser.add_argument("out", type=Path)
    pack_parser.add_argument("--disk-bytes", type=int, default=780 * 1024,
                             help="usable bytes per disk (default: an 800K HFS disk less its directory)")
    pack_parser.add_argument("--jobs", type=int, default=4, help="libraries converted at once")
    lz4_parser = commands.add_parser("lz4", help="the compact data set: packs as E1PZ, or any files as LZ4F")
    lz4_parser.add_argument("kind", choices=("packs", "files"))
    lz4_parser.add_argument("source", type=Path)
    lz4_parser.add_argument("out", type=Path)
    args = parser.parse_args(argv)
    if args.command == "lz4":
        return compress_folder(args.source, args.out, args.kind)
    if args.command == "pack":
        return build_packs(args.gfx, args.out, args.disk_bytes, args.jobs)
    if args.command == "measure":
        return measure(args.gfx, max(1, args.sample))
    return size_census(args.gfx, args.library)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
