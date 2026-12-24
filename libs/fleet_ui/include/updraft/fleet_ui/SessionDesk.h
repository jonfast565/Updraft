#pragma once
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/fleet_ui/SessionPeer.h"
#include "updraft/fleet_ui/SignDesk.h"
#include "updraft/packager_ui/KeyModel.h"
#include "updraft/sealed/Channel.h"
#include "updraft/sealed/Link.h"

#include <QSettings>

#include <functional>
#include <memory>

namespace updraft::fleet_ui {

// A live session on one machine without its window: its screen, or a terminal. This part holds the form that asks for it,
// asks with a signed command, joins the machine at the fleet server's relay, and has the operator compare the machine's
// key until it is known.
class UPDRAFT_FLEET_UI_EXPORT SessionDesk : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SessionWindows")
    Q_PROPERTY(QString machineName READ machineName CONSTANT FINAL)
    Q_PROPERTY(QString about READ about CONSTANT FINAL)
    Q_PROPERTY(QString more READ more CONSTANT FINAL)                    // the longer explanation
    Q_PROPERTY(QString verb READ verb CONSTANT FINAL)                    // the start button
    Q_PROPERTY(QString nameHint READ nameHint CONSTANT FINAL)
    Q_PROPERTY(QString operatorName READ operatorName WRITE setOperatorName NOTIFY changed FINAL)
    Q_PROPERTY(QString nameProblem READ nameProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString minutes READ minutes WRITE setMinutes NOTIFY changed FINAL)
    Q_PROPERTY(QString minutesProblem READ minutesProblem NOTIFY changed FINAL)
    Q_PROPERTY(QString wait READ wait WRITE setWait NOTIFY changed FINAL)
    Q_PROPERTY(QString waitProblem READ waitProblem NOTIFY changed FINAL)
    Q_PROPERTY(updraft::packager_ui::KeyModel *key READ key CONSTANT FINAL)
    Q_PROPERTY(QString whyNot READ whyNot NOTIFY changed FINAL)          // why it can't be asked for now, "" when it can
    Q_PROPERTY(bool asking READ asking NOTIFY changed FINAL)             // on its way to the server
    Q_PROPERTY(bool inSession READ inSession NOTIFY changed FINAL)       // the second page: waiting, live, or what is left of it
    Q_PROPERTY(bool live READ live NOTIFY changed FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY changed FINAL)        // why the last one did not come about, or ended
    Q_PROPERTY(bool keyChanged READ keyChanged NOTIFY changed FINAL)     // it can be connected to for comparing the new key
    Q_PROPERTY(bool verifying READ verifying NOTIFY changed FINAL)       // nobody has checked yet that this is the machine
    Q_PROPERTY(QString verifyText READ verifyText NOTIFY changed FINAL)
    Q_PROPERTY(QString hint READ hint NOTIFY changed FINAL)              // the line at the bottom
    Q_PROPERTY(bool capturing READ capturing WRITE setCapturing NOTIFY changed FINAL)   // the keyboard goes to the machine; the view says so
    Q_PROPERTY(QString endWords READ endWords CONSTANT FINAL)            // what is lost by closing the window
    Q_PROPERTY(updraft::fleet_ui::SignDesk *signing READ signing CONSTANT FINAL)
    Q_PROPERTY(updraft::fleet_ui::SureDesk *sure READ sure CONSTANT FINAL)
public:
    ~SessionDesk() override;
    QString machine() const { return m_machine; }
    QString machineName() const { return m_name; }
    QString about() const { return m_words.about; }
    QString more() const { return m_words.more; }
    QString verb() const { return m_words.start; }
    QString nameHint() const { return m_words.nameHint; }
    QString endWords() const { return m_words.lost; }
    QString operatorName() const { return m_operator; }
    void setOperatorName(const QString &name);
    QString nameProblem() const;
    QString minutes() const { return m_minutes; }
    void setMinutes(const QString &minutes);
    QString minutesProblem() const { return outside(m_minutes, fleet::SessionGrant::kMaxMinutes); }
    QString wait() const { return m_wait; }
    void setWait(const QString &minutes);
    QString waitProblem() const { return outside(m_wait, kMaxWait); }
    packager_ui::KeyModel *key() { return &m_key; }
    QString whyNot() const;
    bool asking() const { return m_asking; }
    bool inSession() const { return m_inSession; }
    virtual bool live() const = 0;
    QString problem() const { return m_problem; }
    bool keyChanged() const { return m_keyChanged; }
    bool verifying() const { return m_verifying; }
    bool verified() const { return m_verified; }
    QString verifyText() const { return m_verifyText; }
    QString hint() const { return m_hint; }
    bool capturing() const { return m_capturing; }
    void setCapturing(bool on);
    SignDesk *signing() { return &m_signing; }
    SureDesk *sure() { return &m_sure; }
    bool signsHere() const { return m_signsHere; }          // the question about a key that is being asked now belongs in this window
    void setKeys(const fleet::CommandKeys &keys) { m_keys = keys; }   // who may sign what, when the console knows
    void setPeer(std::unique_ptr<SessionPeer> peer) { m_peer = std::move(peer); }

    Q_INVOKABLE void start() { begin(false); }
    Q_INVOKABLE void startAndCompare() { begin(true); }     // with a machine whose key changed; for one session
    Q_INVOKABLE void compared(bool same);                   // the operator's word on a key that is not known
    Q_INVOKABLE void end();
    Q_INVOKABLE bool mayClose() const { return m_leaving || !live(); }
    Q_INVOKABLE void askToClose() { askToEnd(true); }       // the window, with a live session in it
    Q_INVOKABLE void askToEnd(bool closing = false);        // one that nobody joined yet ends without a question

signals:
    void changed();
    void closeWanted();                                     // asked and answered
    void keyboardWanted();                                  // the view is what one uses now

protected:
    struct Words { QString about, more, start, nameHint, needsName, lost; };

    SessionDesk(fleet::CommandAction action, ConsoleCore *core, const QString &machine, const QString &machineName, QSettings *settings, Words words, QObject *parent);

    // What differs between a screen and a terminal.
    virtual fleet::BuiltCommand command(const fleet::SessionGrant &common, std::int64_t lastSerial) = 0;
    virtual void connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant &grant, sealed::Handshake::KeyPair keys, const std::string &knownKey) = 0;
    virtual bool connected() const = 0;                     // there is a session, waiting or live
    virtual void accepted() = 0;                            // the operator compared the keys
    virtual void requested() = 0;                           // the machine has the command and is joining
    virtual void hangUp() = 0;                              // ends it; onEnded() follows
    virtual std::string changedKey() const = 0;
    virtual void drop() = 0;                                // the session is over: forget it
    virtual QString reason(const QString &code) const = 0;
    virtual QString howToCompare(const QString &code, const QString &print) const = 0;
    virtual QString liveHint(bool capturing) const = 0;
    virtual void fail(const QString &why);                  // back to the form, which says why

    static QString outside(const QString &number, int most);
    int waitMinutes() const { return m_wait.toInt(); }
    QString whenTold() const;                               // how soon this machine hears of a command
    QString waitingHint() const;
    void setHint(const QString &hint);
    void showHint() { setHint(liveHint(m_capturing)); }
    void onAnswered(const std::string &key, const std::string &code, bool known);
    void onEnded(const QString &reason);
    void backToForm();
    void later(int turn, std::function<void()> f);          // any thread: runs `f` here unless this session is over by then
    int turn() const { return m_turn; }
    void newTurn() { ++m_turn; }                            // what the old session still says is not heard
    void requestHere(const fleet::BuiltCommand &built, const QString &summary, PushController::Done done);   // through the signing review, in this window

    ConsoleCore *m_core;
    QString m_machine, m_name;
    LiveTimer m_poll;

private:
    static constexpr int kMaxWait = 24 * 60;
    void begin(bool compareAnyway);
    QString whyNotSign() const;                             // why the machines would refuse it from this key
    void recognise(bool compareAnyway, const std::string &relay);
    void askFor(const std::string &relay, const std::string &knownKey);
    void join(const fleet::SessionGrant &g, sealed::Handshake::KeyPair keys, const std::string &knownKey, const std::string &ticket);
    void pollCommand();                                     // what the agent said, while waiting

    fleet::CommandAction m_action;
    QSettings m_ownSettings;
    QSettings *m_settings;
    Words m_words;
    std::unique_ptr<SessionPeer> m_peer;
    fleet::CommandKeys m_keys;
    packager_ui::KeyModel m_key;
    SignDesk m_signing;
    SureDesk m_sure;
    keys::KeyRef m_signer;                                  // of the session asked for
    QString m_operator, m_minutes, m_wait, m_problem, m_verifyText, m_hint, m_command;
    std::string m_answerKey;                                // of this session; it is kept once it is verified
    bool m_asking = false, m_inSession = false, m_keyChanged = false, m_verifying = false, m_verified = false, m_capturing = false, m_leaving = false,
         m_signsHere = false, m_named = false;              // m_named: the name was edited, so an empty one is said to be a problem
    int m_turn = 0;
};

} // namespace updraft::fleet_ui
