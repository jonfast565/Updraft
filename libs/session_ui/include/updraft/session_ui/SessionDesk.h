// +--------------------------------------------------------------------------------------------------+
// | File:        SessionDesk.h                                                                       |
// | Description: A live session on one machine without its window: its screen, or a terminal.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/PushController.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet_forms/LiveTimer.h"
#include "updraft/packager_ui/KeyModel.h"
#include "updraft/sealed/Handshake.h"
#include "updraft/sealed/Link.h"
#include "updraft/session_ui/ApproveDesk.h"
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/SessionPeer.h"
#include "updraft/session_ui/SureDesk.h"

#include <QObject>
#include <QSettings>
#include <QStringList>

#include <functional>
#include <memory>

namespace updraft::fleet_ui
{

class ConsoleCore;

// A live session on one machine without its window: its screen, or a terminal. This part holds the form that asks for
// it, asks with an approved command, joins the machine at the fleet server's relay, and has the operator compare the
// machine's key when nobody has vouched for it.
class UPDRAFT_SESSION_UI_EXPORT SessionDesk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SessionWindows")
    Q_PROPERTY(QString machineName READ machineName CONSTANT FINAL)
    Q_PROPERTY(QStringList about READ about CONSTANT FINAL)
    Q_PROPERTY(QStringList more READ more CONSTANT FINAL) // the longer explanation
    Q_PROPERTY(QString verb READ verb CONSTANT FINAL)     // the start button
    Q_PROPERTY(QString minutes READ minutes WRITE setMinutes NOTIFY changed FINAL)
    Q_PROPERTY(QString minutesProblem READ minutesProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString minutesHint READ minutesHint NOTIFY changed FINAL) // what a longer one needs
    Q_PROPERTY(QString wait READ wait WRITE setWait NOTIFY changed FINAL)
    Q_PROPERTY(QString waitProblem READ waitProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::packager_ui::KeyModel* key READ key CONSTANT FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL) // why it can't be asked for now, "" when it can
    Q_PROPERTY(bool asking READ asking NOTIFY changed FINAL)    // on its way to the server
    Q_PROPERTY(
        bool inSession READ inSession NOTIFY changed FINAL) // the second page: waiting, live, or what is left of it
    Q_PROPERTY(bool live READ live NOTIFY changed FINAL)
    Q_PROPERTY(bool waiting READ waiting NOTIFY changed FINAL)     // for the server or the machine
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)  // why the last one did not come about, or ended
    Q_PROPERTY(bool verifying READ verifying NOTIFY changed FINAL) // nobody has checked yet that this is the machine
    Q_PROPERTY(QString verifyText READ verifyText NOTIFY changed FINAL)
    Q_PROPERTY(QString hint READ hint NOTIFY changed FINAL) // the line at the bottom
    Q_PROPERTY(bool capturing READ capturing WRITE setCapturing NOTIFY changed
                   FINAL) // the keyboard goes to the machine; the view says so
    Q_PROPERTY(QString endWords READ endWords NOTIFY changed FINAL) // what is lost by closing the window
    Q_PROPERTY(updraft::fleet_ui::ApproveDesk* approving READ approving CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SureDesk* sure READ sure CONSTANT FINAL)
public:
    ~SessionDesk() override;

    QString machine() const { return m_machine; }

    QString machineName() const { return m_name; }

    QStringList about() const { return m_words.about; }

    QStringList more() const { return m_words.more; }

    QString verb() const { return m_words.start; }

    QString endWords() const { return lost(); }

    QString minutes() const { return m_minutes; }

    void setMinutes(const QString& minutes);

    QString minutesProblem() const { return outside(m_minutes, fleet::SessionGrant::kMaxMinutes); }

    QString wait() const { return m_wait; }

    QString minutesHint() const
    {
        return minutesProblem().isEmpty() && m_minutes.toInt() > fleet::SessionGrant::kUsualMinutes
                   ? tr("Over 8 hours: your account needs the right “unlimited-time”, and the machine's own limit applies.")
                   : QString();
    }

    void setWait(const QString& minutes);

    QString waitProblem() const { return outside(m_wait, kMaxWait); }

    packager_ui::KeyModel* key() { return &m_key; }

    QString whyNot() const;

    bool asking() const { return m_asking; }

    bool inSession() const { return m_inSession; }

    virtual bool live() const = 0;

    virtual bool waiting() const { return m_asking || (m_inSession && connected() && !live() && !m_verifying); }

    QString problem() const { return m_problem; }

    bool verifying() const { return m_verifying; }

    bool verified() const { return m_verified; }

    QString verifyText() const { return m_verifyText; }

    QString hint() const { return m_hint; }

    bool capturing() const { return m_capturing; }

    void setCapturing(bool on);

    ApproveDesk* approving() { return &m_approving; }

    SureDesk* sure() { return &m_sure; }

    void lookedAt(); // its window came to the front

    bool approvesHere() const
    {
        return m_approvesHere;
    } // the question about a key that is being asked now belongs in this window

    Q_INVOKABLE void start();
    Q_INVOKABLE void compared(bool same); // the operator's word on a key that is not known
    Q_INVOKABLE void end();

    Q_INVOKABLE bool mayClose() const { return m_leaving || !live(); }

    Q_INVOKABLE void askToClose() { askToEnd(true); } // the window, with a live session in it

    Q_INVOKABLE void askToEnd(bool closing = false); // one that nobody joined yet ends without a question

signals:
    void changed();
    void closeWanted();    // asked and answered
    void keyboardWanted(); // the view is what one uses now

protected:
    struct Words
    {
        QStringList about; // what it is
        QStringList more;  // what it takes
        QString start;
        QString lost;
    };

    SessionDesk(fleet::CommandAction action, ConsoleCore* core, const QString& machine, const QString& machineName,
                QSettings* settings, Words words, QObject* parent);

    // What differs between a screen and a terminal.
    virtual fleet::BuiltCommand command(const fleet::SessionGrant& common, std::int64_t lastSerial) = 0;
    virtual void connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant& grant,
                           sealed::Handshake::KeyPair keys, const std::string& knownKey) = 0;
    virtual bool connected() const = 0; // there is a session, waiting or live
    virtual void accepted() = 0;        // the operator compared the keys
    virtual void requested() = 0;       // the machine has the command and is joining
    virtual void hangUp() = 0;          // ends it; onEnded() follows
    virtual void drop() = 0;            // the session is over: forget it
    virtual QString reason(const QString& code) const = 0;
    virtual QString howToCompare(const QString& code, const QString& print) const = 0;
    virtual QString liveHint(bool capturing) const = 0;

    virtual QString lost() const { return m_words.lost; } // by ending it

    virtual void fail(const QString& why); // back to the form, which says why

    static QString timeLeft(std::int64_t ends, double roundTripMs); // "12 minutes left · 8 ms"
    static QString outside(const QString& number, int most);

    int waitMinutes() const { return m_wait.toInt(); }

    QString whenTold() const; // how soon this machine hears of a command
    QString waitingHint() const;
    void setHint(const QString& hint);

    void showHint() { setHint(liveHint(m_capturing)); }

    void onAnswered(const std::string& key, const std::string& code, bool known);
    void onEnded(const QString& reason);
    void backToForm();
    void later(int turn, std::function<void()> f); // any thread: runs `f` here unless this session is over by then

    int turn() const { return m_turn; }

    void newTurn() { ++m_turn; } // what the old session still says is not heard

    QSettings* settings() const { return m_settings; }

    void requestHere(const fleet::BuiltCommand& built, const QString& summary,
                     PushController::Done done); // through the approving review, in this window

    ConsoleCore* m_core;
    QString m_machine;
    QString m_name;
    LiveTimer m_poll;

private:
    static constexpr int kMaxWait = 24 * 60;
    QString whyNotApprove() const;                   // why the machines would refuse it from this key
    void gotRelay(int status, const QJsonObject& o); // where the fleet server relays sessions
    void recognise(const std::string& relay);
    void askFor(const std::string& relay, const std::string& knownKey);
    void join(const fleet::SessionGrant& g, sealed::Handshake::KeyPair keys, const std::string& knownKey,
              const std::string& ticket);
    void pollCommand(); // what the agent said, while waiting

    fleet::CommandAction m_action;
    QSettings m_ownSettings;
    QSettings* m_settings;
    Words m_words;
    SessionPeer m_peer;
    packager_ui::KeyModel m_key;
    ApproveDesk m_approving;
    SureDesk m_sure;
    int m_asksEnd = 0;       // the number of the question whether to end it
    keys::KeyRef m_approver; // of the session asked for
    QString m_minutes;
    QString m_wait;
    QString m_problem;
    QString m_verifyText;
    QString m_hint;
    QString m_command;
    bool m_asking = false;
    bool m_inSession = false;
    bool m_verifying = false;
    bool m_verified = false;
    bool m_capturing = false;
    bool m_leaving = false;
    bool m_approvesHere = false;
    int m_turn = 0;
};

} // namespace updraft::fleet_ui
