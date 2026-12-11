// LZ4 blocks (the block format alone: no frame, no checksum), as egf1bit.py writes the small-memory build's data:
// each bitmap of a 1-bit data pack ('E1PZ'), and every file wrapped as 'LZ4F' (the fonts). Decoding is a byte loop
// and a copy, quick enough on a 68000 for a bitmap at a time. docs/DEVIATIONS.md, "The data pack".
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace verity::classic {

// Decodes the LZ4 block `in` (`in_size` bytes) into `out`, stopping once `out_size` bytes are written or the input
// ends. Returns the bytes written; a block that is cut short gives what it had (a file's header read from its first
// bytes), and one that is broken stops where it breaks.
inline std::size_t Lz4Decode(const std::uint8_t* in, std::size_t in_size, std::uint8_t* out, std::size_t out_size)
{
    const std::uint8_t* const in_end = in + in_size;
    std::size_t done = 0;
    while (in < in_end && done < out_size) {
        const unsigned token = *in++;
        std::size_t literals = token >> 4;
        if (literals == 15) {
            unsigned more;
            do {
                if (in >= in_end)
                    return done;
                more = *in++;
                literals += more;
            } while (more == 255);
        }
        if (literals > static_cast<std::size_t>(in_end - in))
            literals = static_cast<std::size_t>(in_end - in);
        if (literals > out_size - done)
            literals = out_size - done;
        std::memcpy(out + done, in, literals);
        in += literals;
        done += literals;
        if (in + 2 > in_end || done >= out_size)
            break; // the last sequence has literals only
        const std::size_t offset = static_cast<std::size_t>(in[0]) | (static_cast<std::size_t>(in[1]) << 8);
        in += 2;
        if (offset == 0 || offset > done)
            break;
        std::size_t match = (token & 15) + 4;
        if ((token & 15) == 15) {
            unsigned more;
            do {
                if (in >= in_end)
                    return done;
                more = *in++;
                match += more;
            } while (more == 255);
        }
        if (match > out_size - done)
            match = out_size - done;
        // Byte by byte: a match may overlap the bytes it is copying (a run).
        const std::uint8_t* from = out + done - offset;
        std::uint8_t* to = out + done;
        for (std::size_t i = 0; i < match; ++i)
            to[i] = from[i];
        done += match;
    }
    return done;
}

// An 'LZ4F' file: the magic, the decoded size (4 bytes, big-endian), then one LZ4 block.
constexpr std::size_t kLz4FileHeader = 8;

inline bool IsLz4File(const std::uint8_t* bytes, std::size_t size)
{
    return size >= kLz4FileHeader && std::memcmp(bytes, "LZ4F", 4) == 0;
}

inline std::size_t Lz4FileSize(const std::uint8_t* bytes)
{
    return (static_cast<std::size_t>(bytes[4]) << 24) | (static_cast<std::size_t>(bytes[5]) << 16) |
           (static_cast<std::size_t>(bytes[6]) << 8) | static_cast<std::size_t>(bytes[7]);
}

} // namespace verity::classic
