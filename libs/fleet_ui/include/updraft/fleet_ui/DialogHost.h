#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QDialog>
#include <QList>
#include <QPointer>
#include <QWidget>
#include <QWindow>

namespace updraft::fleet_ui {

// The window that the console's dialogs and extra windows belong to: a widget, or a Qt Quick window, which a widget
// can't have as its parent.
class UPDRAFT_FLEET_UI_EXPORT DialogHost {
public:
    DialogHost() = default;
    ~DialogHost();
    DialogHost(const DialogHost &) = delete;
    DialogHost &operator=(const DialogHost &) = delete;

    void setWidget(QWidget *w) { m_widget = w; }
    void setWindow(QWindow *w) { m_window = w; }
    QWidget *parent() const { return m_widget; }   // for the constructor; null over a Qt Quick window
    int exec(QDialog &d) const;
    void place(QDialog *d) const;                  // before it is shown: in front of the window, in the console's look
    void keep(QWidget *window);                    // one that stays open: goes with the console

private:
    QPointer<QWidget> m_widget;
    QPointer<QWindow> m_window;
    QList<QPointer<QWidget>> m_kept;
};

} // namespace updraft::fleet_ui
