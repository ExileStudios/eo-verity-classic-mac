#pragma once

#include "LowResource.h"
#include "MapCull.h"

#include <algorithm>
#include <cstdint>

namespace classic {

std::uint32_t ResourceTicks();
void LoadPendingMapGraphics();

struct TileSpan {
    int first;
    int last;

    TileSpan InRange(int cx, int cy, int y, int radius) const
    {
        const int reach = radius - (cy < y ? y - cy : cy - y);
        return {std::max(first, cx - reach), std::min(last, cx + reach)};
    }

    // Intersect an isometric row with the same conservative overhangs used by MayShow().
    TileSpan Visible(int y, int ox, int oy, bool ground = false) const
    {
        const auto& view = MapCull();
        if (!view.active || !view.drawing)
            return *this;
        const int x0 = view.left - kAdjacent - (ground ? 64 : 288) - ox;
        const int x1 = view.right + kAdjacent + (ground ? 0 : 224) - ox;
        const int y0 = view.top - kAdjacent - (ground ? 32 : 96) - oy;
        const int y1 = view.bottom + kAdjacent + (ground ? 0 : 480) - oy;
        return {std::max({first, y + (x0 >> 5), (y0 >> 4) - y}), std::min({last, y + (x1 >> 5), (y1 >> 4) - y})};
    }

    // Do not strand a list cursor on an actor outside the static layer's draw range.
    template <class List> void Include(const List& list, int index, int y, TileSpan limits)
    {
        for (auto i = static_cast<std::size_t>(index); i < list.size() && static_cast<int>(list[i].y) == y; ++i) {
            const int x = static_cast<int>(list[i].x);
            if (x >= limits.first && x <= limits.last) {
                first = std::min(first, x);
                last = std::max(last, x);
            }
        }
    }
};

template <class List> inline bool OnCell(const List& list, int index, int x, int y)
{
    return static_cast<std::size_t>(index) < list.size() && static_cast<int>(list[index].x) == x &&
           static_cast<int>(list[index].y) == y;
}

// Each graphics unit owns its slots. RetroPPC can link weak zero-filled data over other globals.
template <class List> static int GraphicIndex(const List& list, int id)
{
    static unsigned short slots[64]{};
    auto& slot = slots[id & 63];
    if (slot < list.size() && list[slot].graphic_id == id)
        return slot;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (list[i].graphic_id == id) {
            slot = static_cast<unsigned short>(i);
            return static_cast<int>(i);
        }
    }
    return -1;
}

// Screen coordinates of a minimap tile relative to the centre: 14*(dx-dy), 7*(dx+dy).
inline TileSpan MinimapRow(int cx, int cy, int y, int width)
{
    const int dy = y - cy;
    return {std::max({0, cx + dy - 24, cx - dy - 24}), std::min({width, cx + dy + 28, cx - dy + 28})};
}

// Cache the static minimap borders, not blocked cells (a door can change) or occupants.
class MinimapEdges {
public:
    void Reset()
    {
        for (auto& row : rows_)
            row.count = 0;
    }

    template <class Grid> int At(Grid& mask, int x, int y)
    {
        auto& row = rows_[y & 63];
        if (row.count == 0 || row.y != y || x < row.start || x >= row.start + 64) {
            row.y = y;
            row.start = x;
            row.count = 0;
        }
        const int offset = x - row.start;
        while (row.count <= offset) {
            const int col = row.start + row.count;
            const bool left = !col || mask[col - 1][y] == 1;
            const bool up = !y || mask[col][y - 1] == 1;
            const unsigned edge = left ? (up ? 3 : 0) : (up ? 1 : 2);
            auto& byte = row.edges[row.count >> 2];
            if (!(row.count & 3))
                byte = 0;
            byte |= edge << ((row.count & 3) * 2);
            ++row.count;
        }
        return (row.edges[offset >> 2] >> ((offset & 3) * 2)) & 3;
    }

private:
    struct Row {
        int y = 0;
        int start = 0;
        int count = 0;
        unsigned char edges[16]{};
    };
    Row rows_[64];
};

MinimapEdges& Edges();

} // namespace classic
