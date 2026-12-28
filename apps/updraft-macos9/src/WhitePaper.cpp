#include "WhitePaper.h"

#include "MacSystem.h"
#include "Platinum.h"

#include <TextEdit.h>
#include <Quickdraw.h>

namespace updraft::macos9
{

using namespace platinum;

WhitePaper::WhitePaper(WindowPtr window, bool active)
    : m_window(window),
      m_active(active)
{
    if (!MacSystem::color())
    {
        return;
    }

    RGBColor white = kWhite;

    GetBackColor(&m_before);
    BackPat(&qd.white);
    RGBBackColor(&white);
}

WhitePaper::~WhitePaper()
{
    if (!MacSystem::color())
    {
        return;
    }

    RGBBackColor(&m_before);
    SetThemeWindowBackground(m_window, m_active ? kDialogBackground : kInactiveDialogBackground, false);
}

} // namespace updraft::macos9
