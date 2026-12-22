#pragma once
#include "updraft/ui/Export.h"

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

namespace updraft::ui {

// Asks the person at this machine whether someone may see or control it. Closing it, Esc and no answer all mean Deny.
class UPDRAFT_UI_EXPORT DeskConsent : public QDialog {
    Q_OBJECT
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
    explicit DeskConsent(const Ask &ask, int answerSeconds = 30, QWidget *parent = nullptr);

    QPushButton *allowButton() const { return m_allow; }
    QPushButton *denyButton() const { return m_deny; }
    QLabel *question() const { return m_question; }
    QLabel *details() const { return m_details; }
    bool unanswered() const { return m_left <= 0; }   // it closed because nobody answered

protected:
    void changeEvent(QEvent *e) override;

private:
    static QString counted(int n, const QString &one, const QString &many) { return n == 1 ? one : many.arg(n); }
    static QString questionText(const Ask &a);
    static QString askerText(const Ask &a);
    static QString detailText(const Ask &a);
    void fitText();
    void count();
    QLabel *m_question, *m_details, *m_countdown;
    QPushButton *m_allow, *m_deny;
    QTimer m_timer;
    int m_left;
};

} // namespace updraft::ui
