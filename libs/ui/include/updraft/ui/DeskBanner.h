// +--------------------------------------------------------------------------------------------------+
// | File:        DeskBanner.h                                                                        |
// | Description: The strip that says, for as long as it is true, that someone sees or controls this  |
// |              screen or that a macro plays.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/Notice.h"

#include <QElapsedTimer>
#include <QPoint>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// The strip that says, for as long as it is true, that someone sees or controls this screen or that a macro plays. It
// stays above other windows, cannot be hidden, and its End button ends what it speaks of; so does closing it.
class UPDRAFT_UI_EXPORT DeskBanner : public Notice
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DeskBanners")
    Q_PROPERTY(QString text READ text NOTIFY changed FINAL)
    Q_PROPERTY(QString code READ code NOTIFY changed FINAL)
    Q_PROPERTY(QString clock READ clock NOTIFY changed FINAL)
    Q_PROPERTY(bool paused READ paused NOTIFY changed FINAL)
    Q_PROPERTY(bool microphone READ microphone NOTIFY changed FINAL) // they listen to it
    Q_PROPERTY(int room READ room NOTIFY changed FINAL)              // the widest its text may be on this screen
public:
    explicit DeskBanner(QScreen* screen); // where it stays; null = the main screen
    void say(const QString& text);        // who, and what they can do
    void setCode(const QString& code);    // the six digits the other screen shows too
    void setLive(bool live);              // the clock runs from here
    void setPaused(bool paused);          // a macro let go because the person moved the mouse: Continue or End
    void setMicrophone(bool on);          // with a button that turns it off
    void present();                       // shows it at the top of its screen, and keeps it there
    void dismiss();                       // what it spoke of is over

    QScreen* onScreen() const { return m_screen; }

    QString text() const { return m_text; }

    QString code() const { return m_code.isEmpty() ? QString() : tr("Code %1 %2").arg(m_code.left(3), m_code.mid(3)); }

    QString clock() const;

    bool paused() const { return m_paused; }

    bool microphone() const { return m_microphone; }

    int room() const;
    Q_INVOKABLE void grab(); // the mouse took hold of it, and moves it: off what it covers, not off the screen
    Q_INVOKABLE void drag();

signals:
    void changed();
    void endRequested();
    void continueRequested();
    void microphoneOffRequested();

private:
    void place();
    void keepVisible();
    QString m_text;
    QString m_code;
    bool m_paused = false;
    bool m_microphone = false;
    bool m_moved = false;
    QTimer m_timer;
    QElapsedTimer m_since;
    QPoint m_grab;
    QPointer<QScreen> m_screen;
};

} // namespace updraft::ui
