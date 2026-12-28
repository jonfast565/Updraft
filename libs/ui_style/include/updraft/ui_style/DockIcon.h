// +--------------------------------------------------------------------------------------------------+
// | File:        DockIcon.h                                                                          |
// | Description: Gives a menu bar app its Dock icon on a Mac while one of its windows is open.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui_style/Export.h"

#include <QObject>

namespace updraft::ui_style
{

// Gives a menu bar app its Dock icon on a Mac while one of its windows is open. With the icon comes a place in ⌘Tab.
// Banners and short notices don't count. Elsewhere nothing happens.
class UPDRAFT_UI_STYLE_EXPORT DockIcon : public QObject
{
    Q_OBJECT
public:
    explicit DockIcon(QObject* parent = nullptr); // needs the application, watches its windows from then on

    static bool windowOpen();
    bool shown() const;

    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void decide();

    bool m_shown = false;
    bool m_deciding = false;
};

} // namespace updraft::ui_style
