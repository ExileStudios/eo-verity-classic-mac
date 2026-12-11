// Test scripts (VERITY_TRACE builds only): ScriptLocate, from the game's own state, by the game's own screen sums.
#include <vcl.h>
#include "Tmainform.h"
#include "Animationprotector.h"
#include "Ctrl_chest.h"
#include "Ctrl_dialog.h"
#include "Ctrl_game.h"
#include "Pathfinder.h"
#include "Sys_player.h"
#include "ScriptGame.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace {

const int kSides[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};

// How far one walk of the game's goes (PathFinder::FindPath searches 12 steps), and how far the script looks.
constexpr int kOneWalk = 12;
constexpr int kFar = 60;

// The middle of tile `x`, `y` on the screen: the inverse of MapController::UpdateCursorTile, so a click there picks
// that tile.
void TileCentre(int x, int y, int* screen_x, int* screen_y)
{
    *screen_x = 32 * x - 32 * y + MainForm->map->GetScrollOffsetX() + 320;
    *screen_y = 16 * x + 16 * y + MainForm->map->GetScrollOffsetY() + 158;
}

// A tile the game would walk to (PathFinder::FindPath's test).
bool Free(int x, int y)
{
    return x >= 0 && y >= 0 && x <= MainForm->map->GetWidth() && y <= MainForm->map->GetHeight() &&
           !MainForm->map->IsBlocked(x, y) && !MainForm->players->HasPlayerAt(x, y) &&
           !MainForm->npcs->HasNpcAt(x, y);
}

// The steps from the player's tile to every tile within kFar, over the tiles the map does not block: the game's own
// search (PathFinder::FindPath), without its 12-step limit, so a walk that one of the game's cannot make (round a
// fence) is made in parts along the way. Only the square kFar round the player can be reached, so the search keeps
// that square alone, in storage taken once and kept: a 4 MB SE's heap late in a run has no room for a whole map's
// worth each time a walk is planned.
class Steps {
public:
    Steps(int from_x, int from_y)
    {
        const int map_width = MainForm->map->GetWidth() + 1;
        const int map_height = MainForm->map->GetHeight() + 1;
        if (from_x < 0 || from_y < 0 || from_x >= map_width || from_y >= map_height)
            return;
        left_ = std::max(0, from_x - kFar);
        top_ = std::max(0, from_y - kFar);
        width_ = std::min(map_width, from_x + kFar + 1) - left_;
        height_ = std::min(map_height, from_y + kFar + 1) - top_;
        static std::vector<unsigned char> cells;
        static std::vector<std::uint16_t> queue;
        if (cells.capacity() < kWindow * kWindow) {
            cells.reserve(kWindow * kWindow);
            queue.reserve(kReach); // the tiles within kFar steps: a diamond, half the square
        }
        cells.assign(static_cast<std::size_t>(width_ * height_), kUnreached);
        queue.clear();
        cells_ = cells.data();
        queue.push_back(static_cast<std::uint16_t>(Cell(from_x, from_y)));
        cells_[queue.back()] = 0;
        for (std::size_t head = 0; head < queue.size(); ++head) {
            const int at = queue[head];
            const int at_steps = cells_[at] >> 2;
            if (at_steps >= kFar)
                continue;
            for (int side = 0; side < 4; ++side) {
                const int x = left_ + at % width_ + kSides[side][0];
                const int y = top_ + at / width_ + kSides[side][1];
                if (!Inside(x, y) || cells_[Cell(x, y)] != kUnreached || MainForm->map->IsBlocked(x, y))
                    continue;
                cells_[Cell(x, y)] = static_cast<unsigned char>((at_steps + 1) << 2 | side);
                queue.push_back(static_cast<std::uint16_t>(Cell(x, y)));
            }
        }
    }

    // The steps to tile `x`, `y`, or -1 when it is not reached.
    int To(int x, int y) const
    {
        return Inside(x, y) && cells_[Cell(x, y)] != kUnreached ? cells_[Cell(x, y)] >> 2 : -1;
    }

    // The tile one step back toward the player from `x`, `y` (a tile reached, not the player's).
    void Back(int* x, int* y) const
    {
        const int side = cells_[Cell(*x, *y)] & 3;
        *x -= kSides[side][0];
        *y -= kSides[side][1];
    }

private:
    // A cell: the steps (up to kFar) above the side it was reached from.
    static constexpr unsigned char kUnreached = 0xFF;
    static constexpr std::size_t kWindow = 2 * kFar + 1;
    static constexpr std::size_t kReach = 2 * kFar * (kFar + 1) + 1;
    static_assert(kFar < 63 && kWindow * kWindow <= 0x10000, "steps and cell numbers must fit their storage");

    bool Inside(int x, int y) const
    {
        return x >= left_ && y >= top_ && x < left_ + width_ && y < top_ + height_;
    }
    int Cell(int x, int y) const { return (y - top_) * width_ + (x - left_); }

    int left_ = 0;
    int top_ = 0;
    int width_ = 0;
    int height_ = 0;
    unsigned char* cells_ = nullptr;
};

// The free tile beside `x`, `y` (one step straight across) the player reaches in fewest steps, or the player's own
// when already there. False when no side is free and reached.
bool Beside(const Steps& steps, int x, int y, int player_x, int player_y, int* tile_x, int* tile_y,
            int* distance = nullptr)
{
    int best = -1;
    int best_steps = 0;
    for (int side = 0; side < 4; ++side) {
        const int side_x = x + kSides[side][0];
        const int side_y = y + kSides[side][1];
        if (side_x == player_x && side_y == player_y) {
            best = side; // already beside it: the player's own tile, no walk
            best_steps = 0;
            break;
        }
        const int to = steps.To(side_x, side_y);
        if (to < 0 || !Free(side_x, side_y))
            continue;
        if (best < 0 || to < best_steps) {
            best = side;
            best_steps = to;
        }
    }
    if (best < 0)
        return false;
    *tile_x = x + kSides[best][0];
    *tile_y = y + kSides[best][1];
    if (distance)
        *distance = best_steps;
    return true;
}

// The tile a click at screen point `x`, `y` picks: MapController::UpdateCursorTile's sums.
void PointTile(int x, int y, int* tile_x, int* tile_y)
{
    const int shifted_x = x + 620;
    const int shifted_y = y + 640;
    *tile_x = MainForm->map->GetCenterX() + (shifted_y + shifted_x / 2) / 32 - 39;
    *tile_y = MainForm->map->GetCenterY() + (shifted_y + 4 - shifted_x / 2) / 32 - 10;
}

// Whether screen point `x`, `y` is on an npc as the game's click test has it (Sys_mouse.cpp: its feet on its tile, up
// to 70 pixels of it above): a click there talks to the npc instead of walking. With a step's margin all round (a
// tile across, half a tile up and down): on a slow Mac the game takes the click a frame or more after it is planned,
// and an npc walking meanwhile is drawn between two tiles.
bool OnNpc(int x, int y)
{
    constexpr int kMarginX = 32;
    constexpr int kMarginY = 16;
    for (int i = 0; i < static_cast<int>(MainForm->npcs->GetCount()); ++i) {
        const Npc npc = MainForm->npcs->GetNpc(i);
        if (npc.frame_width <= 0 || npc.frame_height <= 0)
            continue;
        const int height = npc.frame_height > 70 ? 70 : npc.frame_height;
        const int npc_x = 32 * static_cast<int>(npc.x) - 32 * static_cast<int>(npc.y) +
                          MainForm->map->GetScrollOffsetX() + 319;
        const int npc_y = 16 * static_cast<int>(npc.x) + 16 * static_cast<int>(npc.y) +
                          MainForm->map->GetScrollOffsetY() + 160;
        if (npc_x - npc.frame_width / 2 - kMarginX <= x && x <= npc_x + npc.frame_width / 2 + kMarginX &&
            npc_y - height - kMarginY <= y && y <= npc_y + 5 + kMarginY)
            return true;
    }
    return false;
}

// A point that picks tile `x`, `y` and is on no npc: its middle, or another point of its diamond. False when there is
// none on the game's screen.
bool ClearPoint(int x, int y, int* screen_x, int* screen_y)
{
    static const int kOffsets[][2] = {{0, 0},   {-16, 0}, {16, 0}, {0, -7}, {0, 7},  {-24, 0},
                                      {24, 0},  {-8, -4}, {8, -4}, {-8, 4}, {8, 4},  {-32 + 6, 0},
                                      {32 - 6, 0}};
    int centre_x = 0;
    int centre_y = 0;
    TileCentre(x, y, &centre_x, &centre_y);
    for (const auto& offset : kOffsets) {
        const int point_x = centre_x + offset[0];
        const int point_y = centre_y + offset[1];
        int tile_x = 0;
        int tile_y = 0;
        PointTile(point_x, point_y, &tile_x, &tile_y);
        if (point_x < 0 || point_x >= 640 || point_y < 0 || point_y >= 305 || tile_x != x || tile_y != y ||
            OnNpc(point_x, point_y))
            continue;
        *screen_x = point_x;
        *screen_y = point_y;
        return true;
    }
    return false;
}

// The point to click to walk to tile `x`, `y`: the tile itself when one of the game's walks reaches it, otherwise the
// furthest tile on the way to it that one does and nobody stands on (the script's next look goes on from there); a
// tile whose every point is on an npc (a click there would talk to it) gives way to the one before it. False when the
// way is not found, or the player stands there.
bool WalkPoint(const Steps& steps, int x, int y, int* screen_x, int* screen_y)
{
    if (steps.To(x, y) <= 0)
        return false;
    while (steps.To(x, y) > kOneWalk || !Free(x, y) || !ClearPoint(x, y, screen_x, screen_y)) {
        steps.Back(&x, &y);
        if (steps.To(x, y) <= 0)
            return false;
    }
    return true;
}

bool GameUp()
{
    return MainForm && MainForm->map && MainForm->npcs && MainForm->players && MainForm->net_client;
}

void PlayerTile(int* x, int* y)
{
    const int me = MainForm->net_client->GetPlayerId();
    *x = MainForm->players->GetX(me);
    *y = MainForm->players->GetY(me);
}

// The npc of record `npc_id` on the screen (drawn, not dying) nearest the player; -1 when there is none.
int NearestNpc(int npc_id, int player_x, int player_y)
{
    int found = -1;
    int found_distance = 0;
    for (int i = 0; i < static_cast<int>(MainForm->npcs->GetCount()); ++i) {
        const Npc npc = MainForm->npcs->GetNpc(i);
        if (npc.npc_id != npc_id || npc.frame_width <= 0 || npc.frame_height <= 0 || npc.dying)
            continue;
        const int distance = std::abs(static_cast<int>(npc.x) - player_x) + std::abs(static_cast<int>(npc.y) - player_y);
        if (found < 0 || distance < found_distance) {
            found = i;
            found_distance = distance;
        }
    }
    return found;
}

} // namespace

bool ScriptLocateTile(ScriptTarget target, int tile_x, int tile_y, int* x, int* y)
{
    if (!GameUp())
        return false;
    int player_x = 0;
    int player_y = 0;
    PlayerTile(&player_x, &player_y);
    switch (target) {
    case ScriptTarget::kTile:
        TileCentre(tile_x, tile_y, x, y);
        return true;
    case ScriptTarget::kWalkTile:
        return WalkPoint(Steps(player_x, player_y), tile_x, tile_y, x, y);
    case ScriptTarget::kBesideTile: {
        const Steps steps(player_x, player_y);
        int side_x = 0;
        int side_y = 0;
        return Beside(steps, tile_x, tile_y, player_x, player_y, &side_x, &side_y) &&
               WalkPoint(steps, side_x, side_y, x, y);
    }
    default:
        return false;
    }
}

bool ScriptLocate(ScriptTarget target, int npc_id, int* x, int* y)
{
    if (!GameUp())
        return false;
    if (target == ScriptTarget::kDialogNext || target == ScriptTarget::kDialogBack) {
        // Sys_mouse.cpp's boxes for the dialog's two buttons; the middle of each.
        const DialogController* dialog = MainForm->animation ? MainForm->animation->dialog : nullptr;
        if (!dialog || !dialog->is_visible)
            return false;
        *x = dialog->window_x + (target == ScriptTarget::kDialogNext ? 228 : 129);
        *y = dialog->window_y + 166;
        return true;
    }
    int player_x = 0;
    int player_y = 0;
    PlayerTile(&player_x, &player_y);
    if (target == ScriptTarget::kBesideNpc) {
        // The one the player reaches a side of in fewest steps.
        const Steps steps(player_x, player_y);
        bool found = false;
        int found_steps = 0;
        int found_x = 0;
        int found_y = 0;
        for (int i = 0; i < static_cast<int>(MainForm->npcs->GetCount()); ++i) {
            const Npc npc = MainForm->npcs->GetNpc(i);
            if (npc.npc_id != npc_id || npc.frame_width <= 0 || npc.frame_height <= 0 || npc.dying)
                continue;
            int side_x = 0;
            int side_y = 0;
            int to = 0;
            if (Beside(steps, static_cast<int>(npc.x), static_cast<int>(npc.y), player_x, player_y, &side_x, &side_y,
                       &to) &&
                (!found || to < found_steps)) {
                found = true;
                found_steps = to;
                found_x = side_x;
                found_y = side_y;
            }
        }
        return found && WalkPoint(steps, found_x, found_y, x, y);
    }
    const int found = NearestNpc(npc_id, player_x, player_y);
    if (found < 0)
        return false;
    const Npc npc = MainForm->npcs->GetNpc(found);
    const int npc_x = static_cast<int>(npc.x);
    const int npc_y = static_cast<int>(npc.y);
    switch (target) {
    case ScriptTarget::kNpc: {
        // Sys_mouse.cpp's box for an npc: its feet on its tile, at most 70 pixels of it above; the middle of that.
        const int height = npc.frame_height > 70 ? 70 : npc.frame_height;
        *x = 32 * npc_x - 32 * npc_y + MainForm->map->GetScrollOffsetX() + 319;
        *y = 16 * npc_x + 16 * npc_y + MainForm->map->GetScrollOffsetY() + 160 - height / 2;
        return true;
    }
    case ScriptTarget::kTowardNpc: {
        const int dx = npc_x - player_x;
        const int dy = npc_y - player_y;
        if (std::abs(dx) >= std::abs(dy))
            *x = dx > 0 ? 0x27 : 0x25; // Right, Left
        else
            *x = dy > 0 ? 0x28 : 0x26; // Down, Up
        *y = 0;
        return true;
    }
    default:
        break; // the dialog's buttons and kBesideNpc answered above; tiles are ScriptLocateTile's
    }
    return false;
}

bool ScriptStateIs(ScriptState state, int arg)
{
    if (!MainForm || !MainForm->animation || !MainForm->animation->game || !MainForm->animation->chest ||
        !MainForm->animation->dialog || !MainForm->map || !MainForm->players || !MainForm->net_client)
        return false;
    const bool box = MainForm->animation->game->message_visible;
    const bool chest = MainForm->animation->chest->is_visible;
    const bool dialog = MainForm->animation->dialog->is_visible;
    const int me = MainForm->net_client->GetPlayerId();
    const bool stand = !MainForm->players->IsWalking(me) && !MainForm->map->IsScrolling() &&
                       !(MainForm->map->path_finder && MainForm->map->path_finder->IsPathActive());
    switch (state) {
    case ScriptState::kBox:
        return box;
    case ScriptState::kChest:
        return chest;
    case ScriptState::kDialog:
        return dialog;
    case ScriptState::kClosed:
        return !box && !chest && !dialog;
    case ScriptState::kStand:
        return stand;
    case ScriptState::kMap:
        return stand && MainForm->map->GetMapId() == arg;
    case ScriptState::kNpc: {
        int x = 0;
        int y = 0;
        return ScriptLocate(ScriptTarget::kNpc, arg, &x, &y);
    }
    }
    return false;
}

ScriptPursuit ScriptAttack(int npc_id, int* x, int* y)
{
    if (!GameUp())
        return ScriptPursuit::kWait;
    if (ScriptLocate(ScriptTarget::kDialogBack, 0, x, y))
        return ScriptPursuit::kDismiss;
    int player_x = 0;
    int player_y = 0;
    PlayerTile(&player_x, &player_y);
    int beside = -1;
    for (int i = 0; i < static_cast<int>(MainForm->npcs->GetCount()); ++i) {
        const Npc npc = MainForm->npcs->GetNpc(i);
        if (npc.npc_id != npc_id)
            continue;
        if (npc.dying)
            return ScriptPursuit::kDone;
        if (npc.frame_width > 0 && npc.frame_height > 0 &&
            std::abs(static_cast<int>(npc.x) - player_x) + std::abs(static_cast<int>(npc.y) - player_y) == 1)
            beside = i;
    }
    if (!ScriptStateIs(ScriptState::kStand, 0))
        return ScriptPursuit::kWait;
    if (beside >= 0) {
        const Npc npc = MainForm->npcs->GetNpc(beside);
        const int dx = static_cast<int>(npc.x) - player_x;
        const int dy = static_cast<int>(npc.y) - player_y;
        const int facing = dx > 0   ? FacingDirection_Right
                           : dx < 0 ? FacingDirection_Left
                           : dy > 0 ? FacingDirection_Down
                                    : FacingDirection_Up;
        if (MainForm->players->GetDirection(MainForm->net_client->GetPlayerId()) == facing)
            return ScriptPursuit::kStrike;
        *x = dx > 0 ? 0x27 : dx < 0 ? 0x25 : dy > 0 ? 0x28 : 0x26; // Right, Left, Down, Up
        *y = 0;
        return ScriptPursuit::kTurn;
    }
    return ScriptLocate(ScriptTarget::kBesideNpc, npc_id, x, y) ? ScriptPursuit::kWalk : ScriptPursuit::kWait;
}

ScriptPursuit ScriptWalk(ScriptTarget target, int a, int b, int start_map, int* x, int* y)
{
    if (!GameUp())
        return ScriptPursuit::kWait;
    if (ScriptLocate(ScriptTarget::kDialogBack, 0, x, y))
        return ScriptPursuit::kDismiss;
    if (MainForm->map->GetMapId() != start_map)
        return ScriptPursuit::kDone;
    if (!ScriptStateIs(ScriptState::kStand, 0))
        return ScriptPursuit::kWait;
    int player_x = 0;
    int player_y = 0;
    PlayerTile(&player_x, &player_y);
    bool there = false;
    switch (target) {
    case ScriptTarget::kWalkTile:
        there = player_x == a && player_y == b;
        break;
    case ScriptTarget::kBesideTile:
        there = std::abs(player_x - a) + std::abs(player_y - b) == 1;
        break;
    case ScriptTarget::kBesideNpc:
        if (NearestNpc(a, player_x, player_y) < 0)
            return ScriptPursuit::kWait; // not on the screen yet (its graphics being read)
        for (int i = 0; i < static_cast<int>(MainForm->npcs->GetCount()) && !there; ++i) {
            const Npc npc = MainForm->npcs->GetNpc(i);
            there = npc.npc_id == a && !npc.dying &&
                    std::abs(static_cast<int>(npc.x) - player_x) + std::abs(static_cast<int>(npc.y) - player_y) == 1;
        }
        break;
    default:
        return ScriptPursuit::kDone; // not a walk
    }
    if (there)
        return ScriptPursuit::kDone;
    const bool found = target == ScriptTarget::kBesideNpc ? ScriptLocate(target, a, x, y)
                                                          : ScriptLocateTile(target, a, b, x, y);
    return found ? ScriptPursuit::kWalk : ScriptPursuit::kNoWay;
}

bool ScriptPlayerAt(int* map, int* x, int* y)
{
    if (!GameUp())
        return false;
    *map = MainForm->map->GetMapId();
    PlayerTile(x, y);
    return true;
}

bool ScriptCursorAt(int x, int y)
{
    if (!MainForm || !MainForm->map)
        return true;
    int tile_x = 0;
    int tile_y = 0;
    PointTile(x, y, &tile_x, &tile_y);
    return MainForm->map->GetCursorX() == tile_x && MainForm->map->GetCursorY() == tile_y;
}
