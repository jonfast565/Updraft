// +--------------------------------------------------------------------------------------------------+
// | File:        WindowPlatform.h                                                                    |
// | Description: Under Wayland no window can stay in front, so the banner of a screen-sharing        |
// |              session would vanish behind the first window that is clicked.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

#include <QByteArray>

namespace updraft::ui
{

// Under Wayland no window can stay in front, so the banner of a screen-sharing session would vanish behind the first
// window that is clicked. As an X11 program (Xwayland) it stays. For main(), before QApplication; what the user chose
// themselves counts more.
class UPDRAFT_UI_EXPORT WindowPlatform
{
public:
    static void choose();
    static void chosen(); // after QApplication: programs started from here choose for themselves
    static QByteArray of(const QByteArray& wayland, const QByteArray& x11,
                         const QByteArray& own); // for QT_QPA_PLATFORM; "" = as it is
};

} // namespace updraft::ui
