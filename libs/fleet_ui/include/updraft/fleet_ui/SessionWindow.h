#pragma once
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/fleet_ui/LiveTimer.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/packager_ui/KeyField.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/sealed/Channel.h"
#include "updraft/sealed/Link.h"
#include "updraft/ui_style/Theme.h"

#include <QFrame>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <memory>

namespace updraft::fleet_ui {

// The keys of the machines this console has connected to, kept in its settings. A machine is recognised by its key
// from the second session on.
class UPDRAFT_FLEET_UI_EXPORT DeskPins {
public:
    explicit DeskPins(QSettings *settings) : m_settings(settings) {}
    std::string key(const QString &machine) const;             // "" = never seen
    QString name(const QString &machine) const;                // what the operator knew it as when they compared
    void set(const QString &machine, const std::string &key, const QString &name);
    static QString fingerprint(const std::string &key);        // for people to compare

private:
    QSettings *m_settings;
};

// A window with a live session on one machine: its screen, or a terminal. This part asks for the session with a signed
// command, joins the machine at the fleet server's relay, and has the operator compare the machine's key the first time.
class UPDRAFT_FLEET_UI_EXPORT SessionWindow : public QWidget {
    Q_OBJECT
public:
    void setKeys(const fleet::CommandKeys &keys) { m_keys = keys; }   // the operators' keys file, when the console has one
    QSpinBox *minutesBox() const { return m_minutes; }
    QSpinBox *waitBox() const { return m_wait; }
    QLineEdit *operatorEdit() const { return m_operator; }
    QLineEdit *keyEdit() const { return m_keyFile; }
    packager_ui::KeyField *keyField() const { return m_keyField; }
    QPushButton *startButton() const { return m_start; }
    QPushButton *acceptKeyButton() const { return m_acceptKey; }      // connect to a changed key, to compare it
    QFrame *verifyBar() const { return m_verify; }                    // "not verified", until the operator compared
    QLabel *verifyText() const { return m_verifyText; }
    QPushButton *matchButton() const { return m_match; }
    QPushButton *differButton() const { return m_differ; }
    bool verified() const { return m_verified; }
    QLabel *problem() const { return m_problem; }

protected:
    struct Words { QString title, about, more, start, operatorHint, needsName; };

    // `settings` keeps the machines' keys, the operator's name and the key file's path (default: the application's).
    SessionWindow(fleet::CommandAction action, QtFleetClient *client, const QString &machine, const QString &machineName, QSettings *settings, QWidget *parent);

    // What differs between a screen and a terminal.
    virtual fleet::BuiltCommand command(const fleet::SessionGrant &common, std::int64_t lastSerial) = 0;
    virtual void connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant &grant, sealed::Handshake::KeyPair keys, const std::string &pinnedKey) = 0;
    virtual bool connected() const = 0;                 // there is a session, waiting or live
    virtual bool live() const = 0;
    virtual void accepted() = 0;                        // the operator compared the keys
    virtual void requested() = 0;                       // the machine has the command and is joining
    virtual void hangUp() = 0;                          // ends it; onEnded() follows
    virtual std::string changedKey() const = 0;
    virtual void drop() = 0;                            // the session is over: forget it
    virtual QString reason(const QString &code) const = 0;
    virtual QString howToCompare(const QString &code, const QString &fingerprint) const = 0;
    virtual void fail(const QString &text);             // back to the first page, which says why

    QWidget *startPage(const Words &words, QWidget *what = nullptr);   // `what`: a choice of what to ask for
    QWidget *verifyPanel();
    void addPages(QWidget *start, QWidget *session);
    void showSession();
    QString whenTold() const;      // how soon this machine hears of a command
    void onAnswered(const std::string &key, const std::string &code, bool known);
    void onCompared(bool same);                         // the operator's word on an unknown key
    void onEnded(const QString &reason);
    void begin();                                       // the Start button
    void say(const QString &text, ui_style::Tone tone);   // on the first page
    std::int64_t lastSerial() const;
    QString keyProblem(fleet::CommandAction action) const;
    void later(int turn, std::function<void()> f);      // any thread: runs `f` here unless this session is over by then
    int turn() const { return m_turn; }
    void newTurn() { ++m_turn; }                        // what the old session still says is not heard
    void closeEvent(QCloseEvent *e) override;
    void changeEvent(QEvent *e) override;

    QtFleetClient *m_client;
    QString m_machine, m_name;
    LiveTimer m_poll;

private:
    void askFor(const std::string &relay);
    void join(const fleet::SessionGrant &g, sealed::Handshake::KeyPair keys, const std::string &ticket);
    void pollCommand();                                 // what the agent said, while waiting

    fleet::CommandAction m_action;
    QSettings m_ownSettings;
    QSettings *m_settings;
    DeskPins m_pins;
    fleet::CommandKeys m_keys;
    Words m_words;
    QStackedWidget *m_pages;
    QSpinBox *m_minutes = nullptr, *m_wait = nullptr;
    QLineEdit *m_operator = nullptr, *m_keyFile = nullptr;
    packager_ui::KeyField *m_keyField = nullptr;
    QPushButton *m_start = nullptr, *m_acceptKey = nullptr;
    QLabel *m_problem = nullptr;
    QFrame *m_verify = nullptr;
    QLabel *m_verifyText = nullptr;
    QPushButton *m_match = nullptr, *m_differ = nullptr;
    std::string m_newKey;                               // answered instead of the known one
    bool m_compareNew = false;                          // the next session may answer with another key, to be compared
    std::string m_answerKey;                            // of this session; saved once it is verified
    bool m_verified = false;
    QString m_command;
    ui_style::Tone m_tone = ui_style::Tone::Danger;
    int m_turn = 0;
};

} // namespace updraft::fleet_ui
