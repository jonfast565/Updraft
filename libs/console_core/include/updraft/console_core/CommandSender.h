// +--------------------------------------------------------------------------------------------------+
// | File:        CommandSender.h                                                                     |
// | Description: The one place the console approves commands and sends them from, whichever window   |
// |              asks for it.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ApprovalQuestion.h"
#include "updraft/console_core/ApprovedScripts.h"
#include "updraft/console_core/Export.h"
#include "updraft/console_core/PushController.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/ui_style/Theme.h"

#include <QObject>
#include <QSet>
#include <QString>

#include <functional>
#include <string>
#include <vector>

namespace updraft::fleet_ui
{

class DraftWatcher;
class FleetTrust;
class JoinDesk;
class PendingWatcher;
class QtFleetClient;
class SessionController;

// The one place the console approves commands and sends them from, whichever window asks for it. Nothing here is taken
// on a window's word: the role, two approvals and the serial are checked again.
class UPDRAFT_CONSOLE_CORE_EXPORT CommandSender : public QObject
{
    Q_OBJECT
public:
    // What it goes by; all of it belongs to the ConsoleCore.
    struct Around
    {
        QtFleetClient* client;
        SessionController* session;
        FleetTrust* trust;
        JoinDesk* joinDesk;
        PendingWatcher* pending;
        DraftWatcher* drafts;
        PrivateScripts* privately;
    };

    explicit CommandSender(const Around& around, QObject* parent = nullptr);

    bool operatorOrSay();                                           // whether the role allows changes; if not, says why
    bool needsTwo(fleet::CommandAction action) const;               // two people approve this
    QString doubts(const std::vector<std::string>& machines) const; // why one may not be the one it is called

    // Approve `command` with `key` and send it through the server; a notice says how it went, and `done` hears it too.
    // A script is encrypted for its machines (PrivateScripts::To).
    void sendCommand(const fleet::Command& command, const keys::KeyRef& key, PushController::Done done = {},
                     const PrivateScripts::To& to = {});
    // Each after the one before, so that serials arrive in order; `done` once all are sent.
    void sendInTurn(std::vector<fleet::Command> commands, const keys::KeyRef& key, PushController::Done done = {});
    void requestControl(const BuiltCommand& built, const QString& summary, const QString& warning = {},
                        PushController::Done done = {}, bool ask = false); // ask: also about harmless work

    // Work that harms nothing and is undone with a click (start or resume a VM, take a snapshot, pause a job, wake, a
    // VM picture) for one machine: with a saved key it is sent without a question. Whatever is not listed is asked
    // about.
    static bool harmless(const fleet::Command& c);
    bool sendsAtOnce(const fleet::Command& c); // a saved key that can be had, and nothing to ask

    void setAskToApprove(ApprovalQuestion::Ask ask)
    {
        m_askToApprove = std::move(ask);
    } // a window's sheet; without it nothing is approved

    // `then` runs once there is a key, and not at all when nothing is to be approved.
    void askKey(const ApprovalQuestion& question,
                std::function<void(const keys::KeyRef&)> then); // the same for anything else that is approved
    void askWhichKey(fleet::CommandAction action, const QString& summary, const QString& warning, const QString& doubt,
                     std::function<void(const keys::KeyRef&)> then);

    qint64 lastSerial() const; // the highest in use, sent or waiting

    const keys::KeyRef& lastKey() const { return m_lastKey; } // which one approved last, offered again

    void rememberKey(const keys::KeyRef& key) { m_lastKey = key; }

    const ApprovedScripts& approvedScripts() const { return m_approvedScripts; }

signals:
    void notice(const QString& text, updraft::ui_style::Tone tone);
    void
    answersExpected(const QString& command); // it was sent, its notice was shown, and machines will say how it went

private:
    std::string account() const;
    void sendAtOnce(const fleet::Command& command, const QString& summary, PushController::Done done);
    void sendApproved(const BuiltCommand& built, const keys::KeyRef& key, PushController::Done done);
    static bool hasResults(const fleet::Command& c); // worth looking at: not a session, nor what only steers other work

    QtFleetClient* m_client;
    SessionController* m_session;
    FleetTrust* m_trust;
    JoinDesk* m_joinDesk;
    PendingWatcher* m_pending;
    DraftWatcher* m_drafts;
    PrivateScripts* m_private;
    ApprovedScripts m_approvedScripts; // the run-script texts this console approved (it can vouch for those)
    ApprovalQuestion::Ask m_askToApprove;
    keys::KeyRef m_lastKey;
    QSet<QString> m_onTheWay; // sent without a question and not answered yet: a second click is not a second command
    qint64 m_lastSent = 0;    // serial of the last command sent, before the server lists it
};

} // namespace updraft::fleet_ui
