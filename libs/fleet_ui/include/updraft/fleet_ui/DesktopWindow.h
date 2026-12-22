#pragma once
#include "updraft/desk/MacroRecorder.h"
#include "updraft/desk/ViewerSession.h"
#include "updraft/fleet_ui/DeskView.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/ui_style/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QWidget>

#include <memory>
#include <mutex>
#include <optional>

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

// One machine's screen: asks for a session (a signed desktop command), waits for the machine and the person at it, then
// shows and, when allowed, controls it. Macros are recorded, edited as text and played here, or pushed as a command.
class UPDRAFT_FLEET_UI_EXPORT DesktopWindow : public QWidget {
    Q_OBJECT
public:
    // `settings` keeps the machines' keys, the operator's name and the key file's path (default: the application's).
    DesktopWindow(QtFleetClient *client, const QString &machine, const QString &machineName, QSettings *settings = nullptr, QWidget *parent = nullptr);
    void setKeys(const fleet::CommandKeys &keys) { m_keys = keys; }   // the operators' keys file
    ~DesktopWindow() override;

    DeskView *view() const { return m_view; }
    QComboBox *scopeBox() const { return m_scope; }
    QSpinBox *minutesBox() const { return m_minutes; }
    QSpinBox *waitBox() const { return m_wait; }
    QLineEdit *operatorEdit() const { return m_operator; }
    QLineEdit *keyEdit() const { return m_keyFile; }
    QPushButton *startButton() const { return m_start; }
    QPushButton *endButton() const { return m_end; }
    QPushButton *acceptKeyButton() const { return m_acceptKey; }      // connect to a changed key, to compare it
    QFrame *verifyBar() const { return m_verify; }                    // "not verified", until the operator compared
    QLabel *verifyText() const { return m_verifyText; }
    QPushButton *matchButton() const { return m_match; }
    QPushButton *differButton() const { return m_differ; }
    bool verified() const { return m_verified; }
    QLabel *problem() const { return m_problem; }
    QLabel *codeLabel() const { return m_code; }
    QLabel *statsLabel() const { return m_stats; }
    QLabel *hint() const { return m_hint; }
    QComboBox *displayBox() const { return m_displays; }
    QCheckBox *actualSize() const { return m_actual; }
    QPushButton *macrosButton() const { return m_macros; }
    QPlainTextEdit *macroText() const { return m_macroText; }
    QPushButton *recordButton() const { return m_record; }
    QPushButton *checkButton() const { return m_check; }
    QPushButton *playButton() const { return m_play; }
    QPushButton *pushButton() const { return m_push; }
    QLabel *macroNote() const { return m_macroNote; }
    bool live() const { return m_live; }

    static QString reasonText(const QString &code);            // why a session or command ended, in words

protected:
    void closeEvent(QCloseEvent *e) override;
    void changeEvent(QEvent *e) override;

private:
    QWidget *startPage();
    QWidget *sessionPage();
    QWidget *macroPanel();
    QWidget *verifyPanel();
    void onAnswered(const std::string &key, const std::string &code, bool known);
    void onCompared(bool same);                                // the operator's word on an unknown key
    void begin();                                              // the Start button
    void askFor(const std::string &relay);
    void connectTo(const fleet::DesktopGrant &grant, desk::Handshake::KeyPair keys, const std::string &ticket);
    void pollCommand();                                        // what the agent said, while waiting
    void onWelcome(const desk::Messages::Welcome &w);
    void onPicture(const desk::ViewerSession::Shown &s);       // on the session's thread
    void onMacro(const desk::Messages::MacroState &m);
    void onEnded(const QString &reason);
    void end();
    void say(const QString &text, ui_style::Tone tone);       // on the first page
    void fail(const QString &text);
    void showLive(bool live);
    void showStats();
    void input(const desk::InputEvent &e);
    void record();
    std::optional<fleet::Macro> macro();                       // the text, checked; says what is wrong
    void pushMacro();
    std::int64_t lastSerial() const;
    QString keyProblem(fleet::CommandAction action) const;
    fleet::CommandKeys m_keys;
    // Any thread: runs `f` here unless this session is over by then.
    void later(int turn, std::function<void()> f);

    QtFleetClient *m_client;
    QString m_machine, m_name;
    QSettings m_ownSettings;
    QSettings *m_settings;
    DeskPins m_pins;

    QStackedWidget *m_pages;
    QComboBox *m_scope;
    QSpinBox *m_minutes, *m_wait;
    QLineEdit *m_operator, *m_keyFile;
    QPushButton *m_start, *m_acceptKey;
    QLabel *m_problem;

    DeskView *m_view;
    QScrollArea *m_scroll;
    QLabel *m_code, *m_stats, *m_hint;
    QComboBox *m_displays;
    QCheckBox *m_actual;
    QPushButton *m_end, *m_macros;
    QWidget *m_macroPanel;
    QFrame *m_verify;
    QLabel *m_verifyText;
    QPushButton *m_match, *m_differ;
    QPlainTextEdit *m_macroText;
    QPushButton *m_record, *m_check, *m_play, *m_push;
    QLabel *m_macroNote;

    std::unique_ptr<desk::ViewerSession> m_session;
    std::string m_newKey;                                      // answered instead of the known one
    bool m_compareNew = false;                                 // the next session may answer with another key, to be compared
    std::string m_answerKey;                                   // of this session; saved once it is verified
    bool m_verified = false;
    QString m_command;
    QTimer m_poll, m_tick;
    ui_style::Tone m_tone = ui_style::Tone::Danger;
    int m_turn = 0;
    bool m_live = false, m_canControl = false, m_macrosAllowed = false, m_playing = false;
    std::optional<desk::MacroRecorder> m_recorder;
    std::mutex m_pictureLock;
    desk::ImagePtr m_newest;                                   // decoded, not shown yet
    desk::Codec m_codec = desk::Codec::Tiles;
};

} // namespace updraft::fleet_ui
