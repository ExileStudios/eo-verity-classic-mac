#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace verity::classic {

struct FileProgress {
    int received = 0;
    int total = 0;
    std::uint32_t shown_at = 0;

    bool Update(std::string_view buffer, int frame_length, std::uint32_t now)
    {
        if (buffer.size() < 5 || buffer[2] != '\xff' || buffer[3] != '\xff')
            return false;

        // [code] Packetcontrols.cpp, HandleRawPacket; Packetproces.cpp, DispatchPacket: PUBs add a part number.
        const int kind = buffer[4];
        const bool map = kind == 4 || kind == 5 || kind == 10;
        const bool pub = kind == 6 || kind == 7 || kind == 8 || kind == 12;
        const int header = pub ? 6 : 5;
        const int available = std::min(frame_length, static_cast<int>(buffer.size()));
        if ((!map && !pub) || frame_length <= header || available < header)
            return false;
        if (received < total && available < frame_length && now - shown_at < 60)
            return false;

        received = available - header;
        total = frame_length - header;
        shown_at = now;
        return true;
    }
};

void ShowFileProgress(std::string_view buffer, int frame_length);
void ClearFileProgress();

} // namespace verity::classic
