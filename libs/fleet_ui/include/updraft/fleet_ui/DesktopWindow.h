#pragma once
#include "updraft/desk/MacroRecorder.h"
#include "updraft/desk/ViewerSession.h"
#include "updraft/fleet_ui/DeskView.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/SessionWindow.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>

#include <memory>
#include <mutex>
#include <optional>

namespace updraft::fleet_ui {

// One machine's screen: asks for a session (a signed desktop command), waits for the machine and the person at it, then
// shows and, when allowed, controls it. Macros are recorded, edited as text and played here, or pushed as a command.
class UPDRAFT_FLEET_UI_EXPORT DesktopWindow : public SessionWindow {
    Q_OBJECT
public:
    // `settings` keeps the machines' keys, the operator's name and the key file's path (default: the application's).
    DesktopWindow(QtFleetClient *client, const QString &machine, const QString &machineName, QSettings *settings = nullptr, QWidget *parent = nullptr);
    ~DesktopWindow() override;

    DeskView *view() const { return m_view; }
    QComboBox *scopeBox() const { return m_scope; }
    QPushButton *endButton() const { return m_end; }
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
    bool live() const override { return m_live; }

    static QString reasonText(const QString &code);            // why a session or command ended, in words

protected:
    fleet::BuiltCommand command(const fleet::SessionGrant &common, std::int64_t lastSerial) override;
    void connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant &grant, sealed::Handshake::KeyPair keys, const std::string &pinnedKey) override;
    bool connected() const override { return m_session != nullptr; }
    void accepted() override;
    void requested() override;
    void hangUp() override;
    std::string changedKey() const override { return m_session ? m_session->changedKey() : std::string(); }
    void drop() override;
    QString reason(const QString &code) const override { return reasonText(code); }
    QString howToCompare(const QString &code, const QString &fingerprint) const override;

private:
    QWidget *sessionPage();
    QWidget *macroPanel();
    void onWelcome(const desk::Messages::Welcome &w);
    void onPicture(const desk::ViewerSession::Shown &s);       // on the session's thread
    void onMacro(const desk::Messages::MacroState &m);
    void showLive(bool live);
    void showStats();
    void input(const desk::InputEvent &e);
    void record();
    std::optional<fleet::Macro> macro();                       // the text, checked; says what is wrong
    void pushMacro();

    QComboBox *m_scope;

    DeskView *m_view;
    QScrollArea *m_scroll;
    QLabel *m_code, *m_stats, *m_hint;
    QComboBox *m_displays;
    QCheckBox *m_actual;
    QPushButton *m_end, *m_macros;
    QWidget *m_macroPanel;
    QPlainTextEdit *m_macroText;
    QPushButton *m_record, *m_check, *m_play, *m_push;
    QLabel *m_macroNote;

    std::unique_ptr<desk::ViewerSession> m_session;
    QTimer m_tick;
    bool m_live = false, m_canControl = false, m_macrosAllowed = false, m_playing = false;
    std::optional<desk::MacroRecorder> m_recorder;
    std::mutex m_pictureLock;
    desk::ImagePtr m_newest;                                   // decoded, not shown yet
    desk::Codec m_codec = desk::Codec::Tiles;
};

} // namespace updraft::fleet_ui
