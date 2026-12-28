#include "PopUp.h"

#include "ButtonLook.h"
#include "Controls.h"
#include "Ink.h"
#include "Platinum.h"

#include <algorithm>
#include <Menus.h>

namespace updraft::macos9
{

void PopUp::draw(const Rect& at, const std::string& text, bool can)
{
    constexpr int kArrow = 24;

    const platinum::ButtonLook look =
    {
        can ? platinum::kActive : platinum::kInactive,
        0,
        0
    };

    platinum::DrawThemeButton(&at, platinum::kPopUpButton, &look, nullptr, nullptr, nullptr, 0);
    Ink::text(text, at.left + 8, at.bottom - 6, at.right - at.left - 8 - kArrow);
}

int PopUp::choose(short menu, const Rect& at, const std::vector<std::string>& names, int chosen)
{
    const MenuHandle list = GetMenuHandle(menu);

    Controls::list(list, names, chosen);

    Point corner =
    {
        at.top,
        at.left
    };

    LocalToGlobal(&corner);

    const long choice = PopUpMenuSelect(list, corner.v, corner.h, short(std::max(0, chosen) + 1));

    return (choice >> 16) == menu ? int(choice & 0xffff) - 1 : -1;
}

} // namespace updraft::macos9
