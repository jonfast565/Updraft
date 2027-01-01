// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleCore.h                                                                       |
// | Description: The console without its window: who is signed in, whose approval counts, what waits |
// |              for a second one, and its notices.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/console_core/FleetSnapshot.h"
#include "updraft/console_core/ScriptNames.h"
#include "updraft/console_core/SendWish.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/rollout/Plan.h"
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/Theme.h"

#include <QObject>
#include <QUrl>

namespace updraft::fleet_ui
{

class CommandSender;
class DraftWatcher;
class FleetSorting;
class FleetTrust;
class JoinDesk;
class MachineOrders;
class PendingWatcher;
class PrivateScripts;
class Publishing;
class PushAgain;
class QtFleetClient;
class ResultsDesk;
class RolloutPlans;
class ScriptDesk;
class ServerAccount;
class ServerCalls;
class SessionController;

// The console without its window: who is signed in, whose approval counts, what waits for a second one, and its
// notices. It has the parts that do the work: CommandSender approves and sends, MachineOrders makes commands for
// machines, ServerCalls asks the server.
class UPDRAFT_CONSOLE_CORE_EXPORT ConsoleCore : public QObject
{
    Q_OBJECT
public:
    explicit ConsoleCore(QtFleetClient* client, QObject* parent = nullptr);
    ~ConsoleCore() override;

    QtFleetClient* client() const { return m_client; }

    SessionController* session() const { return m_session; }

    FleetTrust* fleetTrust() const { return m_trust; }

    JoinDesk* joinDesk() const { return m_joinDesk; } // which machines joined, and whose keys somebody vouched for

    PendingWatcher* pending() const { return m_pending; }

    DraftWatcher* drafts() const { return m_drafts; }

    FleetSorting* sorting() const { return m_sorting; } // the categories of machines, and smart groups

    PrivateScripts* privateScripts() const { return m_private; }

    ScriptDesk* scriptDesk() const { return m_desk; }

    ResultsDesk* resultsDesk() const { return m_resultsDesk; }

    PushAgain* pushAgain() const { return m_pushAgain; }

    CommandSender* sender() const { return m_sender; } // approves and sends

    MachineOrders* orders() const { return m_orders; } // jobs, VMs, waking

    ServerCalls* calls() const { return m_calls; }

    ScriptNames& scriptNames() { return m_scriptNames; }

    // What only a window knows: which machines are chosen in it, and its staged rollouts.
    void setSelectedMachines(std::function<QStringList()> selected) { m_selected = std::move(selected); }

    using Stage = std::function<void(const rollout::Plan& plan, std::function<void()> saved)>;

    void setStage(Stage stage) { m_stage = std::move(stage); }

    bool operatorOrSay(); // whether the role allows changes; if not, says why

    QStringList selectedMachines() const;
    void stage(const rollout::Plan& plan, std::function<void()> saved);
    void openPush(fleet::CommandAction action, const QString& product, const QStringList& machines = {},
                  const fleet::Packages* packages = nullptr, const QString& version = {},
                  const PushTarget* target = nullptr);
    void openFiles(const files::Operation& op, const PushTarget& target); // the same operation on other machines

    // How a window asks what to send, in its sheet. Without it nothing is sent.
    using Ask = std::function<void(const SendWish& wish)>;

    void setAskToSend(Ask ask) { m_askToSend = std::move(ask); }

    PushTarget targetOf(const QString& command) const;

    ServerAccount* serverAccount() const { return m_serverAccount; }

    // Keeps them up to date: where policies go when this server approves, who may approve, and who can read a staged
    // script.
    void follow(Publishing* publishing);
    void follow(RolloutPlans* plans);

    // One window a machine, which the console's window opens.
    void openSession(fleet::CommandAction kind, const QString& machine, const QString& name);

    void openDesktop(const QString& machine, const QString& name)
    {
        openSession(fleet::CommandAction::Desktop, machine, name);
    }

    void openTerminal(const QString& machine, const QString& name)
    {
        openSession(fleet::CommandAction::Terminal, machine, name);
    }

    void openManage(const QString& machine, const QString& name)
    {
        openSession(fleet::CommandAction::Manage, machine, name);
    }

    void openFiles(const QString& machine, const QString& name)
    {
        openSession(fleet::CommandAction::Files, machine, name);
    }

    using OpenSession = std::function<void(fleet::CommandAction kind, const QString& machine, const QString& name)>;

    void setOpenSession(OpenSession open) { m_openSession = std::move(open); }

    void saveCsv(const QString& path, const std::string& csv); // readable only by its owner

    QJsonArray rules() const { return m_rules; }

    void saveRules(const QJsonArray& rules); // PUT /admin/rules, then refresh
    void runFix(const QString& rule, const QStringList& machines);

    int needsAttention() const;

    void showNotice(const QString& text, ui_style::Tone tone) { emit notice(text, tone); }

signals:
    void notice(const QString& text, updraft::ui_style::Tone tone);
    void logged(const QString& text, updraft::ui_style::Tone tone); // for the activity list only
    void notificationRaised(const updraft::notify::Notification& n);
    void statusChanged(bool configured, bool connected, int needsAttention);
    void rulesChanged();
    void adminWanted(const QString& machine, const QString& account,
                     int minutes); // the form to make it an administrator there
    void settingWanted(const QString& machine, const QString& path,
                       const updraft::base::Json& value); // for that machine alone, up to the signature it needs
    void connecting(const QUrl& server);
    void opened(bool ok, const QString& problem); // the first answer after connecting
    void serverChosen(const QUrl& url);           // to remember the address; never carries a token

private:
    void connectAnswers(); // to the lists that the client fetches
    void connectDesks();
    void onConnection(bool ok, const QString& problem);
    void checkEvents();
    void loadRules();
    void setRules(const QJsonArray& rules);
    void trustChanged();
    void askForKey(); // to open encrypted output

    void tellStatus();

    QtFleetClient* m_client;
    SessionController* m_session;
    FleetTrust* m_trust;
    ServerAccount* m_serverAccount;
    JoinDesk* m_joinDesk;
    PendingWatcher* m_pending;
    DraftWatcher* m_drafts;
    PrivateScripts* m_private;
    FleetSorting* m_sorting;
    CommandSender* m_sender;
    ServerCalls* m_calls;
    MachineOrders* m_orders;
    ScriptDesk* m_desk = nullptr;
    ResultsDesk* m_resultsDesk = nullptr;
    PushAgain* m_pushAgain = nullptr;
    std::function<QStringList()> m_selected;
    Stage m_stage;
    ScriptNames m_scriptNames;
    Ask m_askToSend;
    OpenSession m_openSession;
    QJsonArray m_rules;
    int m_lastConnected = -1; // -1 unknown, 0 down, 1 up: only changes are told
    bool m_opening = false;
    FleetSnapshot m_baseline;
    bool m_haveBaseline = false;
    bool m_gotMachines = false;
    bool m_gotCompliance = false;
    bool m_gotCommands = false;
};

} // namespace updraft::fleet_ui
