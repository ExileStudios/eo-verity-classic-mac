#include <vcl.h>

#include "Tmainform.h"

#include "Ctrl_menu.h"
#include "Ctrl_social.h"
#include "Packetoperations.h"

#include <classic/WorldLoad.h>

namespace classic {

namespace {

int LoadingStage(MenuController& menu)
{
    if (!menu.IsEnteringGame())
        return GameText_Wait;
    if (menu.IsMapNeeded())
        return GameText_UpdatingMap;
    if (menu.IsItemFileNeeded())
        return GameText_UpdatingItems;
    if (menu.IsNpcFileNeeded())
        return GameText_UpdatingNpcs;
    if (menu.IsSkillFileNeeded())
        return GameText_UpdatingSkills;
    if (menu.IsClassFileNeeded())
        return GameText_UpdatingClasses;
    return GameText_LoadingGame;
}

void LoadPart(WorldPart part)
{
    if (part == WorldPart::Surfaces) {
        MainForm->gfx->CreateGameGraphics();
    } else if (part == WorldPart::Social) {
        MainForm->animation->social->LoadIgnoreList();
        MainForm->animation->social->LoadFriendList();
    } else {
        MainForm->gfx->LoadGameGraphics(part);
    }
}

} // namespace

bool ShowingWorldLoad()
{
    const auto& menu = *MainForm->animation->menu;
    return MainForm->animation->GetScreenMode() == ScreenMode_Menu && menu.is_loading_world && !menu.is_message_open &&
           !menu.is_form_open && !menu.is_text_window_open;
}

bool AdvanceWorldLoad()
{
    auto& menu = *MainForm->animation->menu;
    if (!ShowingWorldLoad()) {
        menu.world_load.drawn = 0;
        return true;
    }
    const int stage = LoadingStage(menu);
    const bool needs_file = stage != GameText_Wait && stage != GameText_LoadingGame;
    const auto request = [] { MainForm->net_client->sender->RequestGameData(); };
    try {
        return menu.world_load.Advance(menu, stage, needs_file, request, LoadPart);
    } catch (const Classes::EResNotFound& error) {
        MainForm->client->Close();
        menu.ShowMessageBox(MessageBoxKind_Plain, "Missing graphics", error.Message);
        return true;
    }
}

} // namespace classic
