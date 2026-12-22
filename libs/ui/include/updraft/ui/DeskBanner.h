#pragma once
#include "updraft/ui/Export.h"

#include <QElapsedTimer>
#include <QLabel>
#include <QPoint>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QTimer>
#include <QWidget>

namespace updraft::ui {

// The strip that says, for as long as it is true, that someone sees or controls this screen or that a macro plays. It
// stays above other windows, cannot be hidden, and its End button ends what it speaks of; so does closing it.
class UPDRAFT_UI_EXPORT DeskBanner : public QWidget {
    Q_OBJECT
public:
    explicit DeskBanner(QScreen *screen);        // where it stays; null = the main screen
    void say(const QString &text);               // who, and what they can do
    void setCode(const QString &code);           // the six digits the other screen shows too
    void setLive(bool live);                     // the clock runs from here
    void setPaused(bool paused);                 // a macro let go because the person moved the mouse: Continue or End
    void present();                              // shows it at the top of its screen, and keeps it there
    void dismiss();                              // what it spoke of is over
    QScreen *onScreen() const { return m_screen; }

    QPushButton *endButton() const { return m_end; }
    QPushButton *continueButton() const { return m_continue; }
    QLabel *text() const { return m_text; }
    QLabel *code() const { return m_code; }

signals:
    void endRequested();
    void continueRequested();

protected:
    void closeEvent(QCloseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;

private:
    void keepVisible();
    QLabel *m_text, *m_code, *m_time;
    QPushButton *m_end, *m_continue;
    QTimer m_timer;
    QElapsedTimer m_since;
    QPoint m_grab;
    QPointer<QScreen> m_screen;
};

} // namespace updraft::ui
