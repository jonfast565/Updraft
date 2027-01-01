// +--------------------------------------------------------------------------------------------------+
// | File:        PushAgain.h                                                                         |
// | Description: Sends an earlier push once more, to everyone it was for or only where it failed.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/console_core/ScriptRunRequest.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/ui_style/Theme.h"

#include <functional>

namespace updraft::fleet_ui
{

// Sends an earlier push once more, to everyone it was for or only where it failed. What was sent is taken from its
// approved bytes, never from the server's description of it; the new command has its own id, serial and signature.
class UPDRAFT_CONSOLE_CORE_EXPORT PushAgain : public QObject
{
    Q_OBJECT
public:
    // What it uses of the console, which asks, approves and sends.
    struct Console
    {
        std::function<void(const BuiltCommand& built, const QString& summary)> confirm;
        std::function<void(const ScriptRunRequest& r)> script; // scripts have a confirmation of their own
        std::function<std::optional<fleet::Script>(const fleet::Command& c)>
            open; // an encrypted one, with this person's key
        std::function<std::optional<fleet::FileJob>(const fleet::Command& c)> openFiles; // the same
        std::function<void(const files::Operation& op, const PushTarget& target)>
            files;                                          // in the form, where the files are chosen again
        std::function<Trust()> trust;                       // whose signatures count here
        std::function<bool(fleet::CommandAction)> needsTwo; // the trust file asks for a second signature on these
        std::function<qint64()> lastSerial;
        std::function<QString(const QString& command)>
            nameOf{}; // what a script's file was called, "" when that isn't known here
        std::function<void(const QString& text, ui_style::Tone tone)> notice;
    };

    PushAgain(QtFleetClient* client, Console console, QObject* parent = nullptr);

    void again(const QString& command);
    void retryFailed(const QString& command);
    void draft(const fleet::Command& wanted,
               const QString& by); // one that somebody without a key proposed (CommandDraft)

    static bool repeatable(const QJsonObject& command);                   // a row of GET /admin/commands
    static QString describe(const fleet::Command& c);                     // "Install acme-app 2.1.0"
    static QString whom(const PushTarget& t, const QJsonArray& machines); // names each machine: "Lobby, Lab host"

private:
    static PushTarget among(PushTarget failed, const fleet::Command& sent);
    void fetch(const QString& command, std::function<PushTarget(const fleet::Command&)> target);
    void offer(fleet::Command sent, const PushTarget& target, const QString& from = {}); // from: whose draft it is
    void refused(int status, const QJsonObject& body);

    QtFleetClient* m_client;
    Console m_console;
};

} // namespace updraft::fleet_ui
