#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/SessionWindow.h"
#include "updraft/fleet_ui/TerminalView.h"
#include "updraft/terminal/ViewerSession.h"

#include <mutex>
#include <string>

namespace updraft::fleet_ui {

// A shell on one machine, as its agent's account: asked for with a signed terminal command, which the machine's owner must
// allow. Closing the window ends the shell and what runs in it.
class UPDRAFT_FLEET_UI_EXPORT TerminalWindow : public SessionWindow {
    Q_OBJECT
public:
    TerminalWindow(QtFleetClient *client, const QString &machine, const QString &machineName, QSettings *settings = nullptr, QWidget *parent = nullptr);
    ~TerminalWindow() override;

    TerminalView *view() const { return m_view; }
    QPushButton *endButton() const { return m_end; }
    QPushButton *againButton() const { return m_again; }       // after it ended: back to the first page
    QPushButton *copyButton() const { return m_copy; }
    QPushButton *pasteButton() const { return m_paste; }
    QFrame *pasteBar() const { return m_pasteBar; }            // several lines are only pasted after a second look
    QPushButton *pasteAnyway() const { return m_pasteAnyway; }
    QPushButton *pasteCancel() const { return m_pasteCancel; }
    QLabel *who() const { return m_who; }
    QLabel *note() const { return m_note; }                    // how it ended
    QLabel *hint() const { return m_hint; }
    bool live() const override { return m_live; }
    static QString reasonText(const QString &code);

protected:
    fleet::BuiltCommand command(const fleet::SessionGrant &common, std::int64_t lastSerial) override;
    void connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant &grant, sealed::Handshake::KeyPair keys, const std::string &pinnedKey) override;
    bool connected() const override { return m_session != nullptr; }
    void accepted() override;
    void requested() override;
    void hangUp() override;
    std::string changedKey() const override { return m_session ? m_session->changedKey() : std::string(); }
    void drop() override;
    void fail(const QString &text) override;
    void changeEvent(QEvent *e) override;
    QString reason(const QString &code) const override;
    QString howToCompare(const QString &code, const QString &fingerprint) const override;

private:
    QWidget *sessionPage();
    QWidget *pastePanel();
    void onWelcome(const terminal::Messages::Welcome &w);
    void onOutput(const std::string &data);                    // on the session's thread
    void showOutput();
    void onTyped(const QByteArray &bytes);
    void onPaste(const QString &text);
    void showHint(bool capturing);
    void showStats();
    void showTones();
    void showLive(bool live);

    TerminalView *m_view = nullptr;
    QLabel *m_who, *m_stats, *m_hint, *m_note = nullptr, *m_pasteText;
    QPushButton *m_end, *m_again, *m_copy, *m_paste, *m_pasteAnyway, *m_pasteCancel;
    QFrame *m_pasteBar = nullptr;
    QTimer m_tick;
    QString m_pending;                                         // to be pasted, once someone looked at it
    std::unique_ptr<terminal::ViewerSession> m_session;
    std::optional<int> m_exitCode;
    std::int64_t m_ends = 0;                                   // when the time allowed is up, in ms since the epoch
    bool m_live = false, m_shown = false;                      // m_shown: it was live, and what it showed is still there
    std::mutex m_outputLock;
    std::string m_output;                                      // not shown yet
};

} // namespace updraft::fleet_ui
