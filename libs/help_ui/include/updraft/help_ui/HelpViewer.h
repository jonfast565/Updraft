// +--------------------------------------------------------------------------------------------------+
// | File:        HelpViewer.h                                                                        |
// | Description: Shows the help of a program, one for each: in the system's viewer, or else in our   |
// |              window.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help_ui/HelpWindow.h"
#include "updraft/help_ui/SystemHelp.h"

#include <functional>
#include <memory>

namespace updraft::help_ui
{

// Shows the help of a program, one for each: in the system's viewer, or else in our window. While it lives, every
// window's way to the help (quick_style::HelpDoor) leads here.
class UPDRAFT_HELP_UI_EXPORT HelpViewer
{
public:
    using System = std::function<bool(const QString& topic)>;

    explicit HelpViewer(QSettings* settings, System system = &SystemHelp::open); // `settings` has to outlive it
    ~HelpViewer();
    HelpViewer(const HelpViewer&) = delete;
    HelpViewer& operator=(const HelpViewer&) = delete;
    void show(const QString& where); // an article, or a page of a window

    HelpWindow* window() const { return m_window.get(); } // null until it was needed

private:
    QSettings* m_settings;
    System m_system;
    std::unique_ptr<HelpWindow> m_window;
};

} // namespace updraft::help_ui
