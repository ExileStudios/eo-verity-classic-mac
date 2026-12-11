#ifndef VERITY_CLASSIC_SCRIPT_GAME_H
#define VERITY_CLASSIC_SCRIPT_GAME_H

// Test scripts (VERITY_TRACE builds only): where a thing in the game is on the game's 640x480 screen, for a script
// step that names an npc or a map tile rather than a point, wherever the player and the npcs are by then. The steps
// are still mouse clicks and keys; this only says where to click or which arrow to press.
enum class ScriptTarget {
    kNpc,        // on the npc itself (talking to it)
    kBesideNpc,  // the free tile next to it the player reaches in fewest steps (the game walks there)
    kTowardNpc,  // the arrow that turns the player to it
    kDialogNext, // the open quest dialog's right button (the next page, or OK on the last)
    kDialogBack, // its left button (the page before, or Cancel on the first)
    kTile,       // on a map tile (a chest, a door)
    kWalkTile,   // a map tile to walk to
    kBesideTile, // the free tile next to a map tile the player reaches in fewest steps, to walk to
};

// The nearest npc of record `npc_id` on the screen (for kBesideNpc, the one whose side the player reaches in fewest
// steps). For kNpc and kBesideNpc, the point in `x`, `y`; for kTowardNpc, the arrow's virtual key in `x`. False when
// there is none, or no free tile beside one that the player can reach. The dialog's buttons ignore `npc_id`, and are
// false when no dialog is open.
bool ScriptLocate(ScriptTarget target, int npc_id, int* x, int* y);

// kTile, kWalkTile, kBesideTile for map tile `tile_x`, `tile_y`: the point in `x`, `y`. The way is the game's own
// search's (PathFinder::FindPath: the tiles the map does not block), and a walk further than the game takes in one
// (12 steps) goes by way of the furthest tile on the way that one reaches. False when the player can not get there.
bool ScriptLocateTile(ScriptTarget target, int tile_x, int tile_y, int* x, int* y);

// What a script can wait for in the game, where the screen never keeps still (animated tiles, npcs walking about).
enum class ScriptState {
    kBox,    // a message box is up (the safety note on entering)
    kChest,  // a chest's window is open
    kDialog, // an npc's quest dialog is open
    kClosed, // none of those three
    kStand,  // the player is standing: no step, walk or scroll under way
    kMap,    // the player stands on map `arg`
    kNpc,    // npc `arg` is on the screen (drawn: its graphics read)
};

bool ScriptStateIs(ScriptState state, int arg);

// A script's attack on the npcs of record `npc_id` (its "attack npc" step): what it needs now. A walk under way waits;
// an npc beside the player (one tile straight across) is struck once faced, or faced (the arrow in `x`); otherwise the
// player walks beside the nearest (the point in `x`, `y`). Done when one of them dies. An npc's quest dialog open
// (a click went to its sprite) is cancelled first: kDismiss, the Cancel button's point in `x`, `y`.
enum class ScriptPursuit { kWait, kDone, kStrike, kTurn, kWalk, kNoWay, kDismiss };

ScriptPursuit ScriptAttack(int npc_id, int* x, int* y);

// A script's walk ("walk npc", "walk tile", "walk beside"): kBesideNpc (`a` the npc's record), kWalkTile or kBesideTile
// (tile `a`, `b`). A walk under way waits; done once the player is there (beside one of the npcs, on the tile, beside
// the tile) or on a map other than `start_map` (a warp took the player on); otherwise the point to click next in `x`,
// `y`, again after each walk the game takes (one goes 12 steps at most, and an npc in the way can stop one); kNoWay
// when the player can not get there (the npc behind a fence), which ends the walk where the player is.
ScriptPursuit ScriptWalk(ScriptTarget target, int a, int b, int start_map, int* x, int* y);

// The map the player is on, and the player's tile (for the trace); false before the game is up.
bool ScriptPlayerAt(int* map, int* x, int* y);

// Whether the game has taken the mouse to screen point `x`, `y`: its cursor tile is the one under that point. It works
// the tile out in its own time after a move (MapController::UpdateCursorTile), and a click on the map walks to the
// cursor tile, so a script's click on the map waits for this between moving and pressing.
bool ScriptCursorAt(int x, int y);

#endif
