// +--------------------------------------------------------------------------------------------------+
// | File:        SetupWindow.h                                                                       |
// | Description: The window of a SetupWizard (qml/SetupMain.qml), in the publisher's colour.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/quick_style/Engine.h"
#include "updraft/setup_ui/SetupWizard.h"

#include <QIcon>
#include <QQuickWindow>

#include <memory>

namespace updraft::setup_ui
{

// The window of a SetupWizard (qml/SetupMain.qml), in the publisher's colour. It has an engine of its own for that, so
// other windows of the application keep theirs.
class UPDRAFT_SETUP_UI_EXPORT SetupWindow : public QObject
{
    Q_OBJECT
public:
    SetupWindow(setup::SetupSession& session, Mode mode, QObject* parent = nullptr);
    ~SetupWindow() override;

    SetupWizard* wizard() { return &m_wizard; }

    QQuickWindow* window() const { return m_window.get(); }

    void show();

private:
    QIcon icon() const;
    SetupWizard m_wizard; // before the window, which reads it
    quick_style::Engine m_engine;
    std::unique_ptr<QQuickWindow> m_window;
};

} // namespace updraft::setup_ui
