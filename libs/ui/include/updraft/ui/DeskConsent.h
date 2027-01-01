// +--------------------------------------------------------------------------------------------------+
// | File:        DeskConsent.h                                                                       |
// | Description: Asks the person at this machine whether someone may see or control it.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/Notice.h"

#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui
{

// Asks the person at this machine whether someone may see or control it. Closing it, Esc, Return and no answer all mean
// Deny.
class UPDRAFT_UI_EXPORT DeskConsent : public Notice
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DeskController")
    Q_PROPERTY(QString title READ title CONSTANT FINAL)
    Q_PROPERTY(bool microphone READ microphone CONSTANT FINAL) // what is asked is only that
    Q_PROPERTY(QString question READ question CONSTANT FINAL)
    Q_PROPERTY(QStringList points READ points CONSTANT FINAL)
    Q_PROPERTY(QString countdown READ countdown NOTIFY counted FINAL)
    Q_PROPERTY(bool mayNarrow READ mayNarrow CONSTANT FINAL) // the screen alone can be allowed, too
public:
    struct Ask
    {
        QString name;         // whose signature the request has, as the trust file calls them
        bool verified = true; // false: any program of this user's could have made the request and the name
        bool control = false; // they may take it at any time; else only seeing
        int minutes = 0;
        QString macro; // set: play this macro instead of sharing the screen
        int steps = 0;
        int seconds = 0;
        bool pausesForYou = true;    // a macro stops when the person uses the mouse; false where that cannot be told
        bool desktopAsksToo = false; // Wayland: the desktop's own dialog follows
        bool holds = false;          // their own mouse and keyboard may do nothing meanwhile
        bool sound = false;          // they may hear this computer, and speak through it
        bool microphone = false;     // instead of all that: may they listen to it, in a session that is on
    };

    explicit DeskConsent(const Ask& ask, int answerSeconds = 30, QObject* parent = nullptr);

    QString title() const { return m_title; }

    QString question() const { return m_question; }

    QStringList points() const { return m_points; }

    QString countdown() const;

    bool allowed() const { return m_allowed; }

    bool unanswered() const { return m_left <= 0; } // it closed because nobody answered

    bool microphone() const { return m_microphone; }

    bool mayNarrow() const { return m_mayNarrow; }

    bool onlySeeing() const { return m_onlySeeing; } // allowed, but not to control it

    Q_INVOKABLE void allow() { end(true); }

    Q_INVOKABLE void allowSeeing()
    {
        m_onlySeeing = true;
        end(true);
    }

    Q_INVOKABLE void deny() { end(false); }

signals:
    void counted();
    void finished(bool allowed); // once

private:
    static QString amount(int n, const QString& one, const QString& many) { return n == 1 ? one : many.arg(n); }

    static QString questionText(const Ask& a);
    static QString askerText(const Ask& a);
    static QString titleText(const Ask& a);
    static QStringList macroPoints(const Ask& a);
    static QStringList sharePoints(const Ask& a);
    static QStringList allPoints(const Ask& a);
    void end(bool allowed);
    QString m_title;
    bool m_microphone;
    QString m_question;
    QStringList m_points;
    QTimer m_timer;
    int m_left;
    bool m_mayNarrow;
    bool m_onlySeeing = false;
    bool m_allowed = false;
    bool m_ended = false;
};

} // namespace updraft::ui
