// +--------------------------------------------------------------------------------------------------+
// | File:        TerminalDesk.h                                                                      |
// | Description: A shell on one machine, as its agent's account, without its window: asked for with  |
// |              an approved terminal command, which the machine's owner must allow.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session_ui/Export.h"
#include "updraft/session_ui/SessionDesk.h"
#include "updraft/session_ui/TerminalPane.h"
#include "updraft/terminal/ViewerSession.h"

#include <QTimer>

#include <mutex>
#include <optional>
#include <string>

namespace updraft::fleet_ui
{

// A shell on one machine, as its agent's account, without its window: asked for with an approved terminal command,
// which the machine's owner must allow. Deleting it ends the shell and what runs in it.
class UPDRAFT_SESSION_UI_EXPORT TerminalDesk : public SessionDesk
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by SessionWindows")
    Q_PROPERTY(updraft::fleet_ui::TerminalPane* pane READ pane CONSTANT FINAL)
    Q_PROPERTY(QString title READ title NOTIFY titleChanged FINAL)
    Q_PROPERTY(QString who READ who NOTIFY changed FINAL) // account, machine and shell
    Q_PROPERTY(QString shell READ shell NOTIFY changed FINAL)
    Q_PROPERTY(QString stats READ stats NOTIFY statsChanged FINAL) // time left and round trip
    Q_PROPERTY(QString note READ note NOTIFY changed FINAL)        // how it ended, over what it showed
    Q_PROPERTY(bool endedWell READ endedWell NOTIFY changed FINAL)
    Q_PROPERTY(bool mayCopy READ mayCopy NOTIFY changed FINAL)
    Q_PROPERTY(bool mayEnd READ mayEnd NOTIFY changed FINAL)
    Q_PROPERTY(bool mayAsk READ mayAsk NOTIFY changed FINAL) // it ended: a new one can be asked for
    Q_PROPERTY(QString pasteQuestion READ pasteQuestion NOTIFY pasteChanged
                   FINAL) // several lines are only pasted after a second look
    Q_PROPERTY(QString copyKeys READ copyKeys CONSTANT FINAL)
    Q_PROPERTY(QString pasteKeys READ pasteKeys CONSTANT FINAL)
public:
    TerminalDesk(ConsoleCore* core, const QString& machine, const QString& machineName, QSettings* settings = nullptr,
                 QObject* parent = nullptr);
    ~TerminalDesk() override;
    static QString reasonText(const QString& code); // why it did not start, or how it ended

    TerminalPane* pane() { return &m_pane; }

    QString title() const;

    QString who() const { return m_who; }

    QString shell() const { return m_shell; }

    QString stats() const { return m_stats; }

    QString note() const { return m_note; }

    bool endedWell() const { return m_exitCode && *m_exitCode == 0; }

    bool live() const override { return m_live; }

    bool mayCopy() const { return m_live || m_shown; }

    bool mayEnd() const { return connected(); }

    bool mayAsk() const { return !m_live && m_shown && !connected(); }

    QString pasteQuestion() const { return m_pasteQuestion; }

    static QString copyKeys() { return TerminalPane::copyKeys(); }

    static QString pasteKeys() { return TerminalPane::pasteKeys(); }

    Q_INVOKABLE void copy() const { m_pane.copy(); }

    Q_INVOKABLE void paste();
    Q_INVOKABLE void answerPaste(bool yes);
    Q_INVOKABLE void again(); // back to the form

signals:
    void titleChanged();
    void statsChanged();
    void pasteChanged();

protected:
    fleet::BuiltCommand command(const fleet::SessionGrant& common, std::int64_t lastSerial) override;
    void connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant& grant,
                   sealed::Handshake::KeyPair keys, const std::string& knownKey) override;

    bool connected() const override { return m_session != nullptr; }

    void accepted() override;
    void requested() override;
    void hangUp() override;
    void drop() override;
    void fail(const QString& why) override;
    QString reason(const QString& code) const override;
    QString howToCompare(const QString& code, const QString& print) const override;
    QString liveHint(bool capturing) const override;

private:
    static QString clean(const std::string& s);

    terminal::ViewerSession::Events events();
    void onWelcome(const terminal::Messages::Welcome& w);
    void onOutput(const std::string& data); // on the session's thread
    void showOutput();
    void onTyped(const QByteArray& bytes);
    void onPaste(const QString& text);
    void showStats();
    void setLive(bool live);

    TerminalPane m_pane;
    QTimer m_tick;
    QString m_programsTitle;
    QString m_who;
    QString m_shell;
    QString m_stats;
    QString m_note;
    QString m_pasteQuestion;
    QString m_pending; // to be pasted, once someone looked at it
    std::optional<int> m_exitCode;
    std::int64_t m_ends = 0; // when the time allowed is up, in ms since the epoch
    // m_shown: it was live, and what it showed is still there
    bool m_live = false;
    bool m_shown = false;
    std::mutex m_outputLock;
    std::string m_output;                               // not shown yet
    std::unique_ptr<terminal::ViewerSession> m_session; // last: its thread uses the ones above
};

} // namespace updraft::fleet_ui
