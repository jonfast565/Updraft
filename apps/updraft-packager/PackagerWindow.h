#pragma once
#include "updraft/packager_ui/PackagerView.h"

#include <QMainWindow>

// The packager in a window of its own.
class PackagerWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit PackagerWindow(QSettings *settings);
    updraft::packager_ui::PackagerView *view() const { return m_view; }

protected:
    void changeEvent(QEvent *e) override;
    bool eventFilter(QObject *watched, QEvent *e) override;   // a file dropped on the app's icon

private:
    void applyStyle();
    updraft::packager_ui::PackagerView *m_view;
};
