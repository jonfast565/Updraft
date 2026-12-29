// +--------------------------------------------------------------------------------------------------+
// | File:        HelpWindow.h                                                                        |
// | Description: Updraft's own help window (qml/HelpMain.qml).                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/help_ui/HelpDesk.h"

#include <QQuickWindow>

#include <memory>

class QSettings;

namespace updraft::help_ui
{

// Updraft's own help window (qml/HelpMain.qml).
class UPDRAFT_HELP_UI_EXPORT HelpWindow : public QObject
{
    Q_OBJECT
public:
    HelpWindow(const help::HelpBook& book, QSettings* settings, QObject* parent = nullptr); // both outlive it

    HelpDesk* desk() { return &m_desk; }

    QQuickWindow* window() const { return m_window.get(); }

    void show(const QString& topic); // and in front of the others

private:
    HelpDesk m_desk; // before the window, which reads it
    std::unique_ptr<QQuickWindow> m_window;
};

} // namespace updraft::help_ui
