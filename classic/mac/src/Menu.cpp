#include <vcl.h>

#include "Tmainform.h"

#include "Ctrl_menu.h"
#include "Gfx_menu.h"

#include <classic/Menu.h>

namespace classic {

namespace {

int StaticPage()
{
    if (!LowResource() || !MainForm || !MainForm->animation || MainForm->animation->GetScreenMode() != ScreenMode_Menu)
        return 0;
    auto& animation = *MainForm->animation;
    const auto& menu = *animation.menu;
    if (menu.is_loading_world || menu.is_form_open || menu.is_message_open || menu.is_text_window_open)
        return 0;
    switch (animation.GetSubState()) {
    case MenuScreen_Main:
    case MenuScreen_Login:
    case MenuScreen_GridAccountName:
    case MenuScreen_CreateAccount:
    case MenuScreen_CharacterSelect:
        return animation.GetSubState();
    default:
        return 0;
    }
}

unsigned Hovered(int page, const MenuController& m)
{
    if (page == MenuScreen_CharacterSelect)
        return m.corner_close_hover | (m.new_character_button_hover << 1) | (m.change_password_button_hover << 2) |
               (m.first_slot_login_hover << 3) | (m.first_slot_delete_hover << 4) | (m.second_slot_login_hover << 5) |
               (m.second_slot_delete_hover << 6) | (m.third_slot_login_hover << 7) | (m.third_slot_delete_hover << 8);
    if (page == MenuScreen_CreateAccount)
        return m.corner_close_hover | (m.account_create_button_hover << 1) | (m.account_cancel_button_hover << 2);
    return m.create_account_button_hover | (m.play_button_hover << 1) | (m.credits_button_hover << 2) |
           (m.exit_button_hover << 3) | (m.login_ok_button_hover << 4) | (m.login_cancel_button_hover << 5);
}

// [code] Gfx_menu.cpp, DrawMainMenuButtons, DrawConfirmButtons, DrawAccountCreationButtons and DrawCharacterSelect.
// Restore the backdrop first: the two states of a keyed button need not have identical masks.
void DrawButtons(int page, unsigned changed, unsigned lit)
{
    auto& graphics = *MainForm->gfx->menu;
    auto& surface = *MainForm->OffscreenSurface;
    const auto put = [&](int x, int y, TDx_DrawSurface* sheet, Windows::TRect rect) {
        Windows::TRect under(x, y, x + rect.right - rect.left, y + rect.bottom - rect.top);
        ChangedMenuRows().Include(under.top, under.bottom);
        surface.BltFast(x, y, graphics.background, &under, DDBLTFAST_WAIT);
        surface.BltFast(x, y, sheet, &rect, DDBLTFAST_SRCCOLORKEY | DDBLTFAST_WAIT);
    };
    for (int i = 0; changed; ++i, changed >>= 1, lit >>= 1) {
        if (!(changed & 1))
            continue;
        const int state = lit & 1;
        if (page == MenuScreen_CharacterSelect || page == MenuScreen_CreateAccount) {
            if (!i)
                put(589, 0, graphics.corner_button, graphics.GetCornerButtonRect(state));
            else if (page == MenuScreen_CreateAccount)
                put(i == 1 ? 358 : 480, 416, graphics.wide_buttons, graphics.GetWideButtonRect(i - 1, state));
            else if (i <= 2)
                put(i == 1 ? 332 : 452, 416, graphics.wide_buttons, graphics.GetWideButtonRect(i == 1 ? 0 : 3, state));
            else {
                const int slot = (i - 3) / 2;
                const int remove = (i - 3) % 2;
                put(495, 93 + slot * 124 + remove * 28, graphics.small_buttons,
                    graphics.GetSmallButtonRect(2 + remove, state));
            }
        } else if (i < 4) {
            put(25, 280 + i * 40, graphics.main_menu_buttons, graphics.GetMainMenuButtonRect(i, state));
        } else if (page == MenuScreen_Login) {
            put(i == 4 ? 360 : 452, 388, graphics.small_buttons, graphics.GetSmallButtonRect(i - 4, state));
        } else if (page == MenuScreen_GridAccountName) {
            put(i == 4 ? 382 : 474, 391, graphics.small_buttons, graphics.GetSmallButtonRect(i == 4 ? 4 : 1, state));
        }
    }
}

} // namespace

bool InteractiveMenu()
{
    return StaticPage() != 0;
}

MenuPaint PrepareMenu()
{
    static MenuCache cache;
    ChangedMenuRows() = {};
    const int page = StaticPage();
    auto& edits = *MainForm->edits;
    if (!page || MainForm->show_frame_rate || edits.edits.size() > 32)
        return cache.Next(0, 0, 0, 0, true);

    unsigned caret = 0;
    unsigned dirty = 0;
    const bool replaced = edits.ConsumeTextChanged();
    unsigned bit = 1;
    for (auto& edit : edits.edits) {
        if (edit.focused && edits.caret_enabled && edits.caret_blink_on)
            caret |= bit;
        if (edit.dirty || replaced)
            dirty |= bit;
        edit.dirty = false;
        bit <<= 1;
    }
    const unsigned buttons = Hovered(page, *MainForm->animation->menu);
    const MenuPaint paint = cache.Next(page, buttons, caret, dirty, MainForm->flip_needed || MainForm->redraw_needed);
    MainForm->redraw_needed = false;
    if (paint.buttons)
        DrawButtons(page, paint.buttons, buttons);
    if (!paint.full && paint.edits) {
        unsigned remaining = paint.edits;
        for (const auto& edit : edits.edits) {
            if (remaining & 1)
                ChangedMenuRows().Include(edit.y, edit.y + edit.height + 1);
            remaining >>= 1;
        }
    }
    if (paint.buttons || paint.edits)
        MainForm->flip_needed = true;
    return paint;
}

} // namespace classic
