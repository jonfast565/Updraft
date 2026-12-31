// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleCore.h                                                                       |
// | Description: The console without its window: who is signed in, whose signatures count, what      |
// |              waits for a second signature, and every request that changes something.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/ApprovalQuestion.h"
#include "updraft/console_core/ApprovedScripts.h"
#include "updraft/console_core/DraftWatcher.h"
#include "updraft/console_core/Export.h"
#include "updraft/console_core/FleetSnapshot.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/console_core/PendingWatcher.h"
#include "updraft/console_core/PushAgain.h"
#include "updraft/console_core/PushController.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/console_core/ScriptNames.h"
#include "updraft/console_core/ServerAccount.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet/WakePlan.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/SessionController.h"

#include <QPointer>
#include <QSet>

namespace updraft::fleet_ui
{

class Publishing;
class RolloutPlans;

// The console without its window: who is signed in, whose signatures count, what waits for a second signature, and
// every request that changes something. This is the one place the console approves and sends from, whichever window
// asks for it. A window shows its notices, and keeps nothing here from being checked again: the role, two signatures,
// the serial.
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

    const ApprovedScripts& approvedScripts() const { return m_approvedScripts; }

    ScriptNames& scriptNames() { return m_scriptNames; }

    // What only a window knows: which machines are chosen in it, and its staged rollouts.
    void setSelectedMachines(std::function<QStringList()> selected) { m_selected = std::move(selected); }

    using Stage = std::function<void(const rollout::Plan& plan, std::function<void()> saved)>;

    void setStage(Stage stage) { m_stage = std::move(stage); }

    bool operatorOrSay(); // whether the role allows changes; if not, says why

    // Approve `command` with `key` and send it through the server; a notice says how it went, and `done` hears it too.
    // A script is encrypted for its machines (PrivateScripts::To).
    void sendCommand(const fleet::Command& command, const keys::KeyRef& key, PushController::Done done = {},
                     const PrivateScripts::To& to = {});
    void openPush(fleet::CommandAction action, const QString& product, const QStringList& machines = {},
                  const fleet::Packages* packages = nullptr, const QString& version = {},
                  const PushTarget* target = nullptr);
    // How a window asks what to send, in its sheet. Without it nothing is sent.
    using Ask = std::function<void(fleet::CommandAction action, const QString& product, const QString& version,
                                   const fleet::Packages* packages, const PushTarget& target)>;

    void setAskToSend(Ask ask) { m_askToSend = std::move(ask); }

    PushTarget targetOf(const QString& command) const;
    // Stop, pause or resume a job, or one op on a VM: a command for that one machine, approved once the key is given.
    static BuiltCommand jobCommand(fleet::JobControl::Op op, const QString& command, const QStringList& machines,
                                   qint64 lastSerial);
    static BuiltCommand vmCommand(fleet::VmEntry::Op op, const QStringList& vms, const QString& machine,
                                  qint64 lastSerial, const QString& snapshot = {});
    // The question before it is approved: what it does and, for a revert or a deleted snapshot, what is lost (""
    // otherwise).
    static QString vmSummary(const fleet::VmEntry& e, const QString& machineName);
    void vmCopies(const QString& machine, const fleet::Vms& copies); // all of one VM
    void vmOp(const QString& machine, fleet::VmEntry::Op op, const QStringList& vms, const QString& snapshot);
    // The jobs one by one, on every machine: "Stop 3 jobs:\nScript (bash) on Lab host\n...". One question for all of
    // them.
    void controlJobs(fleet::JobControl::Op op, const QList<QJsonObject>& jobs);
    // The same for those of them that it makes sense for; `op` as a window has it, so any number.
    void controlFitting(int op, const QList<QJsonObject>& jobs);
    void requestPicture(const QString& machine, const QString& vm);
    void changeAccount(const QString& machine, const fleet::AccountChange& change);
    // `then` runs once there is a key, and not at all when nothing is to be approved.
    void askKey(const ApprovalQuestion& question,
                std::function<void(const keys::KeyRef&)> then); // the same for anything else that is approved
    void askWhichKey(fleet::CommandAction action, const QString& summary, const QString& warning, const QString& doubt,
                     std::function<void(const keys::KeyRef&)> then);

    bool needsTwo(fleet::CommandAction action) const
    {
        return fleet::Rights::needsTwo(m_trust->trust(), action);
    } // two people approve this

    ServerAccount* serverAccount() const { return m_serverAccount; }

    // Keeps them up to date: where policies go when this server approves, who may approve, and who can read a staged
    // script.
    void follow(Publishing* publishing);
    void follow(RolloutPlans* plans);

    void setAskToApprove(ApprovalQuestion::Ask ask)
    {
        m_askToApprove = std::move(ask);
    } // a window's sheet; without it nothing is approved

    // Work that harms nothing and is undone with a click (start or resume a VM, take a snapshot, pause a job, wake, a
    // VM picture) for one machine: with a saved key it is sent without a question. Whatever is not listed is asked
    // about.
    static bool harmless(const fleet::Command& c);
    bool sendsAtOnce(const fleet::Command& c); // a saved key that can be had, and nothing to ask
    void requestControl(const BuiltCommand& built, const QString& summary, const QString& warning = {},
                        PushController::Done done = {}, bool ask = false); // ask: also about harmless work
    qint64 lastSerial() const;                                             // the highest in use, sent or waiting

    // One window a machine, which the console's window opens.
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

    using OpenSession = std::function<void(fleet::CommandAction kind, const QString& machine, const QString& name)>;

    void setOpenSession(OpenSession open) { m_openSession = std::move(open); }

    QJsonObject machineById(const QString& id) const;
    void askHowToWake(const QStringList& machines);
    QString whyNotForget() const; // "" for an admin
    static QString forgetQuestion(const QStringList& names);
    void forget(const QStringList& machines); // for good; the window has asked
    using Found = std::function<void(const QString& problem, const QStringList& ids, int undetermined)>;
    void findMachines(const QString& where, Found done); // a condition in the rule language
    // What the server has on one machine: GET /admin/machines/<id>, then the history of each metric.
    void loadMachine(const QString& id, std::function<void(const QJsonObject&)> detail,
                     std::function<void(const QString& metric, const QJsonArray& points)> history,
                     std::function<void()> failed);
    void loadFacts(
        std::function<void(const QJsonArray& machines)> done); // every machine, with what it reported about itself
    void loadComplianceHistory(const QString& rule,
                               std::function<void(const QJsonArray& days)> done); // "" = all rules together
    void saveCsv(const QString& path, const std::string& csv);                    // readable only by its owner

    // A change on the server, then a refresh or the reason why not.
    void send(const QByteArray& method, const QString& path, const QJsonObject& body, const QString& done);
    // The same for several machines (path + id), and one notice when all have answered: "Forgot 2 of 3. Lobby: ...".
    void sendEach(const QByteArray& method, const QString& path, const QStringList& machines, const QJsonObject& body,
                  const QString& verb, const QString& after = {});

    QJsonArray rules() const { return m_rules; }

    void saveRules(const QJsonArray& rules); // PUT /admin/rules, then refresh
    void runFix(const QString& rule, const QStringList& machines);

    int needsAttention() const;

    void showNotice(const QString& text, ui_style::Tone tone) { emit notice(text, tone); }

signals:
    void notice(const QString& text, updraft::ui_style::Tone tone);
    void logged(const QString& text, updraft::ui_style::Tone tone); // for the activity list only
    void
    answersExpected(const QString& command); // it was sent, its notice was shown, and machines will say how it went
    void notificationRaised(const updraft::notify::Notification& n);
    void statusChanged(bool configured, bool connected, int needsAttention);
    void rulesChanged();
    void adminWanted(const QString& machine, const QString& account,
                     int minutes); // the form to make it an administrator there
    void settingWanted(const QString& machine, const QString& path,
                       const updraft::base::Json& value); // for that machine alone, up to the signature it needs
    void machinesTouched();                               // what is shown about a machine may be out of date
    void connecting(const QUrl& server);
    void opened(bool ok, const QString& problem); // the first answer after connecting
    void serverChosen(const QUrl& url);           // to remember the address; never carries a token

private:
    using JobMachines =
        std::map<QString, QStringList>; // one command controls one command's work, on any of its machines

    void connectAnswers(); // to the lists that the client fetches
    void connectDesks();
    ScriptDesk::Console scriptConsole();
    PushAgain::Console pushConsole();
    void onConnection(bool ok, const QString& problem);
    void checkEvents();
    void loadRules();
    void setRules(const QJsonArray& rules);
    void trustChanged();
    std::string account() const;
    void askForKey(); // to open encrypted output
    void wake(const fleet::WakePlan& plan);
    static QString whenResumed(qsizetype timed, qsizetype all); // of the paused jobs: those that are schedules
    void controlSeveral(fleet::JobControl::Op op, const QList<QJsonObject>& jobs, const JobMachines& machines,
                        const QString& later);
    // None, and a notice says why, when one of them can't be made.
    std::optional<std::vector<fleet::Command>> jobCommands(fleet::JobControl::Op op, const JobMachines& machines);
    void sendAtOnce(const fleet::Command& command, const QString& summary, PushController::Done done);
    void sendApproved(const BuiltCommand& built, const keys::KeyRef& key, PushController::Done done);
    void
    sendInTurn(std::vector<fleet::Command> commands, const keys::KeyRef& key,
               PushController::Done
                   done = {}); // each after the one before, so that serials arrive in order; `done` once all are sent
    static bool hasResults(const fleet::Command& c); // worth looking at: not a session, nor what only steers other work
    static QString refusal(int status, const QJsonObject& answer);
    void openSession(fleet::CommandAction kind, const QString& machine, const QString& name);

    QtFleetClient* m_client;
    void tellStatus();
    SessionController* m_session;
    FleetTrust* m_trust;
    ServerAccount* m_serverAccount;
    JoinDesk* m_joinDesk;
    PendingWatcher* m_pending;
    DraftWatcher* m_drafts;
    PrivateScripts* m_private;
    FleetSorting* m_sorting;
    ScriptDesk* m_desk = nullptr;
    ResultsDesk* m_resultsDesk = nullptr;
    PushAgain* m_pushAgain = nullptr;
    std::function<QStringList()> m_selected;
    Stage m_stage;
    ApprovedScripts m_approvedScripts; // the run-script texts this console approved (it can vouch for those)
    ScriptNames m_scriptNames;
    Ask m_askToSend;
    OpenSession m_openSession;
    ApprovalQuestion::Ask m_askToApprove;
    keys::KeyRef m_lastKey;   // which key the last approved control used, offered again
    QSet<QString> m_onTheWay; // sent without a question and not answered yet: a second click is not a second command
    qint64 m_lastSent = 0;    // serial of the last command sent, before the server lists it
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
