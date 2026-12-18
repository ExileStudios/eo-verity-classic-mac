#pragma once

#include <array>
#include <cstdint>
#include <cstring>

namespace classic {

struct CompactInput {
    std::array<std::uint8_t, 256> keys{};
    int typing = 0;

    void Change(int code, bool down, bool modifier)
    {
        if (code <= 0 || code >= static_cast<int>(keys.size()) || down == (keys[code] != 0))
            return;
        keys[code] = down ? 0x80 : 0;
        if (!modifier)
            typing += down ? 1 : -1;
    }

    void Clear()
    {
        keys.fill(0);
        typing = 0;
    }

    void CopyTo(std::uint8_t (&out)[256]) const { std::memcpy(out, keys.data(), keys.size()); }
};

inline CompactInput& Input()
{
    static CompactInput input;
    return input;
}

} // namespace classic
