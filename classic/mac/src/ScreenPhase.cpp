// Which of the game's screens is showing, for the host's layout of a screen smaller than the game's 640 x 480
// (src/ScreenLayout.cpp). Built as a game unit: it reads the game's own state.
#include <vcl.h>
#include "Tmainform.h"
#include "Animationprotector.h"

#include <classic/ScreenLayout.h>

namespace verity::classic {

ScreenPhase ScreenPhaseNow()
{
    if (!MainForm || !MainForm->animation)
        return ScreenPhase::kOther;
    switch (MainForm->animation->GetScreenMode()) {
    case ScreenMode_Game:
        return ScreenPhase::kGame;
    case ScreenMode_Menu:
        switch (MainForm->animation->GetSubState()) {
        case MenuScreen_Main:
        case MenuScreen_Login:
        case MenuScreen_GridAccountName:
        case MenuScreen_PasswordGrid:
            return ScreenPhase::kTitle;
        case MenuScreen_CharacterSelect:
            return ScreenPhase::kCharacterSelect;
        default:
            return ScreenPhase::kOther;
        }
    default:
        return ScreenPhase::kOther;
    }
}

} // namespace verity::classic
