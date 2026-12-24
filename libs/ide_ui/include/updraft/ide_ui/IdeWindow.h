#pragma once
#include "updraft/ide_ui/IdeDesk.h"

#include <QQuickWindow>

namespace updraft::setup_ui { class SetupWindow; }

namespace updraft::ide_ui {

// The IDE's window (qml/IdeMain.qml), and the wizard's while it is previewed. A script dropped on the app's icon is opened in it.
class UPDRAFT_IDE_UI_EXPORT IdeWindow : public QObject {
    Q_OBJECT
public:
    explicit IdeWindow(QSettings *settings = nullptr, QObject *parent = nullptr);   // `settings` has to outlive it
    ~IdeWindow() override;
    void takeFiles();                                     // the ones the system gives the app; in the IDE's own app only
    IdeDesk *desk() { return &m_desk; }
    QQuickWindow *window() const { return m_window.get(); }
    setup_ui::SetupWindow *preview() const { return m_preview.get(); }   // null without one
    void show();                                          // and in front of the others

signals:
    void quitRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *e) override;

private:
    void showPreview();
    IdeDesk m_desk;                                       // before the windows, which read it
    std::unique_ptr<QQuickWindow> m_window;
    std::unique_ptr<setup_ui::SetupWindow> m_preview;
};

} // namespace updraft::ide_ui
