#include <classic/MapGrid.h>

#include <cassert>

int main()
{
    int width = 0;
    int height = 0;
    classic::MapGrid<unsigned short, 4> grid(&width, &height);

    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y)
            grid[x][y] = 7;
    assert(grid[3][3] == 7);
    grid[3][3] = 8;
    grid[3][2] = 9;
    grid[3][1] = 10;

    width = 1;
    height = 2;
    grid.Clear();
    assert(grid.StoredBytes() == 0);
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y)
            assert(grid[x][y] == 0);

    grid[1][2] = 11;
    width = 3;
    height = 3;
    assert(grid[1][2] == 11);
    assert(grid[3][3] == 0);
}
