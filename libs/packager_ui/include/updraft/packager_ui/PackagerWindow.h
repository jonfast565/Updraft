// +--------------------------------------------------------------------------------------------------+
// | File:        PackagerWindow.h                                                                    |
// | Description: The packager in a window of its own (qml/PackagerMain.qml).                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/packager_ui/PackagerDesk.h"

#include <QQuickWindow>

#include <memory>

namespace updraft::packager_ui
{

// The packager in a window of its own (qml/PackagerMain.qml). A file dropped on the app's icon is opened in it.
class UPDRAFT_PACKAGER_UI_EXPORT PackagerWindow : public QObject
{
    Q_OBJECT
public:
    explicit PackagerWindow(QSettings* settings, QObject* parent = nullptr);

    PackagerDesk* desk() { return &m_desk; }

    QQuickWindow* window() const { return m_window.get(); }

    void show(); // and in front of the others

signals:
    void quitRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    PackagerDesk m_desk; // before the window, which reads it
    std::unique_ptr<QQuickWindow> m_window;
};

} // namespace updraft::packager_ui
