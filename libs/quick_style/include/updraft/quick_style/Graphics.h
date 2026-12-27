// +--------------------------------------------------------------------------------------------------+
// | File:        Graphics.h                                                                          |
// | Description: Windows are drawn by the graphics card, or without one (virtual machines, remote    |
// |              desktops, Haiku) by Qt's software renderer.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Export.h"

#include <QStringList>

class QQuickWindow;

namespace updraft::quick_style
{

// Windows are drawn by the graphics card, or without one (virtual machines, remote desktops, Haiku) by Qt's software
// renderer. Make one first in main(): when the graphics cannot start, the program ends and this starts it again without
// them, after everything it held (its tray icon, its single-instance lock) was let go.
class UPDRAFT_QUICK_STYLE_EXPORT Graphics
{
public:
    Graphics(int argc, char** argv, const QStringList& again = {});
    ~Graphics();
    Graphics(const Graphics&) = delete;
    Graphics& operator=(const Graphics&) = delete;
    static void watch(QQuickWindow* window);
    static bool software();

private:
    QStringList m_arguments;
};

} // namespace updraft::quick_style
