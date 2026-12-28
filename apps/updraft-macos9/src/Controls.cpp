#include "Controls.h"

#include "MacFile.h"

#include <OSUtils.h>

namespace updraft::macos9
{

using namespace platinum;

ControlHandle Controls::add(WindowPtr window, Kind kind, const Rect& place, const char* title, ControlHandle inside)
{
    Str255 name;

    MacFile::pstring(title, name);

    const ControlHandle handle = control(window, place, name, kind.value, kind.most, kind.kind, 0);

    const FontStyle style =
    {
        kUseFont,
        kSmallSystemFont,
        0,
        0,
        0,
        0,
        {},
        {}
    };

    if (inside)
    {
        EmbedControl(handle, inside);
    }

    if (kind.small)
    {
        SetControlFontStyle(handle, &style);
    }

    return handle;
}

void Controls::text(ControlHandle control, const std::string& s)
{
    SetControlData(control, kWholeControl, kTextTag, long(s.size()), s.data());
}

void Controls::title(ControlHandle control, const std::string& s)
{
    Str255 title;

    MacFile::pstring(s, title);
    SetControlTitle(control, title);
}

void Controls::ring(ControlHandle button, bool there)
{
    const Boolean is = there;

    SetControlData(button, kWholeControl, kDefaultTag, sizeof is, &is);
}

// The names may have any character, and AppendMenu gives some of them a meaning.
void Controls::list(MenuHandle menu, const std::vector<std::string>& names, int chosen)
{
    while (CountMItems(menu) > int(names.size()))
    {
        DeleteMenuItem(menu, CountMItems(menu));
    }

    for (std::size_t i = 0; i < names.size(); ++i)
    {
        const short item = short(i + 1);
        Str255 name;

        MacFile::pstring(names[i], name);

        if (CountMItems(menu) < item)
        {
            AppendMenu(menu, "\px");
        }

        SetMenuItemText(menu, item, name);
        CheckItem(menu, item, int(i) == chosen);
    }
}

void Controls::press(ControlHandle button)
{
    long ended = 0;

    HiliteControl(button, kButtonPart);
    Delay(8, &ended);
    HiliteControl(button, 0);
}

} // namespace updraft::macos9
