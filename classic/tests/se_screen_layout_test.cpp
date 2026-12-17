#include <classic/ScreenLayout.h>

#include <cassert>

int main()
{
    using namespace verity::classic;

    ScreenPiece pieces[kMostPieces]{};
    const ::classic::PopupRect login{264, 282, 328, 166};
    assert(BuildScreenLayout(ScreenPhase::kTitle, &login, 1, 512, 342, pieces) == 4);

    const ::classic::PopupRect error{175, 166, 290, 157};
    const int count = BuildScreenLayout(ScreenPhase::kTitle, &error, 1, 512, 342, pieces);
    assert(count == 5);
    const ScreenPiece& top = pieces[count - 1];
    assert(top.dst_x % 8 == 0);
    assert(top.src_x - top.dst_x == 80 && top.src_y - top.dst_y == 138);
    assert(top.src_x <= error.x && top.src_x + top.width >= error.x + error.w);
    assert(top.src_y == error.y && top.height == error.h);
}
