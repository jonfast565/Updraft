#pragma once
#include "updraft/ui/Export.h"
#include "updraft/ui/Notice.h"

#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace updraft::ui {

// Asks the person at this machine whether someone may see or control it. Closing it, Esc, Return and no answer all mean Deny.
class UPDRAFT_UI_EXPORT DeskConsent : public Notice {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by DeskController")
    Q_PROPERTY(QString title READ title CONSTANT FINAL)
    Q_PROPERTY(QString question READ question CONSTANT FINAL)
    Q_PROPERTY(QString details READ details CONSTANT FINAL)
    Q_PROPERTY(QString countdown READ countdown NOTIFY counted FINAL)
public:
    struct Ask {
        QString name;                 // what the signed command calls them; nobody checked it
        QString signer;               // the owner's name for the key that signed: this one is checked, and shown instead
        bool signedByFleet = true;    // false: any program of this user's could have made the request
        bool control = false;         // else only seeing
        int minutes = 0;
        QString macro;                // set: play this macro instead of sharing the screen
        int steps = 0, seconds = 0;
        bool pausesForYou = true;     // a macro stops when the person uses the mouse; false where that cannot be told
        bool desktopAsksToo = false;  // Wayland: the desktop's own dialog follows
    };
    explicit DeskConsent(const Ask &ask, int answerSeconds = 30, QObject *parent = nullptr);

    QString title() const { return m_title; }
    QString question() const { return m_question; }
    QString details() const { return m_details; }
    QString countdown() const;
    bool allowed() const { return m_allowed; }
    bool unanswered() const { return m_left <= 0; }   // it closed because nobody answered
    Q_INVOKABLE void allow() { end(true); }
    Q_INVOKABLE void deny() { end(false); }

signals:
    void counted();
    void finished(bool allowed);                      // once

private:
    static QString amount(int n, const QString &one, const QString &many) { return n == 1 ? one : many.arg(n); }
    static QString questionText(const Ask &a);
    static QString askerText(const Ask &a);
    static QString detailText(const Ask &a);
    void end(bool allowed);
    QString m_title, m_question, m_details;
    QTimer m_timer;
    int m_left;
    bool m_allowed = false, m_ended = false;
};

} // namespace updraft::ui
