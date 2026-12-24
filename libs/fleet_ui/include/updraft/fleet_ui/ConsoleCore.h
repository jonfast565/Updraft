#pragma once
#include "updraft/fleet/WakePlan.h"
#include "updraft/fleet_ui/DesktopWindow.h"
#include "updraft/fleet_ui/DialogHost.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/fleet_ui/FleetSorting.h"
#include "updraft/fleet_ui/FleetTrust.h"
#include "updraft/fleet_ui/JoinDesk.h"
#include "updraft/fleet_ui/PushAgain.h"
#include "updraft/fleet_ui/PushController.h"
#include "updraft/fleet_ui/ResultsDesk.h"
#include "updraft/fleet_ui/ScriptDesk.h"
#include "updraft/fleet_ui/SecondSignature.h"
#include "updraft/fleet_ui/SessionController.h"
#include "updraft/fleet_ui/ServerAccount.h"
#include "updraft/fleet_ui/SignQuestion.h"
#include "updraft/fleet_ui/SignedScripts.h"
#include "updraft/fleet_ui/TerminalWindow.h"

#include <QHash>
#include <QPointer>
#include <QSet>

namespace updraft::fleet_ui {

class Publishing;
class RolloutPlans;

// The console without its window: who is signed in, whose signatures count, what waits for a second signature, and every request
// that changes something. This is the one place the console signs and sends from, whichever window asks for it. A window
// shows its notices, and keeps nothing here from being checked again: the role, two signatures, the serial.
class UPDRAFT_FLEET_UI_EXPORT ConsoleCore : public QObject {
    Q_OBJECT
public:
    explicit ConsoleCore(QtFleetClient *client, QObject *parent = nullptr);
    ~ConsoleCore() override;

    QtFleetClient *client() const { return m_client; }
    DialogHost *host() { return &m_host; }
    SessionController *session() const { return m_session; }
    FleetTrust *fleetTrust() const { return m_trust; }
    JoinDesk *joinDesk() const { return m_joinDesk; }     // which machines joined, and whose keys somebody vouched for
    PendingWatcher *pending() const { return m_pending; }
    FleetSorting *sorting() const { return m_sorting; }   // the categories of machines, and smart groups
    PrivateScripts *privateScripts() const { return m_private; }
    ScriptDesk *scriptDesk() const { return m_desk; }
    ResultsDesk *resultsDesk() const { return m_resultsDesk; }
    PushAgain *pushAgain() const { return m_pushAgain; }
    const SignedScripts &signedScripts() const { return m_signedScripts; }
    // What only a window knows: which machines are chosen in it, and its staged rollouts.
    void setSelectedMachines(std::function<QStringList()> selected) { m_selected = std::move(selected); }
    using Stage = std::function<void(const rollout::Plan &plan, std::function<void()> saved)>;
    void setStage(Stage stage) { m_stage = std::move(stage); }

    bool operatorOrSay();                              // whether the role allows changes; if not, says why
    QString connectWithToken(const QUrl &url, const QByteArray &token);   // the shared admin token; why not, or ""

    // Sign `command` with `key` and send it through the server; a notice says how it went, and `done` hears it too.
    // A script is encrypted for its machines; leaveOut: without those it can't be encrypted for, instead of not at all.
    void sendCommand(const fleet::Command &command, const keys::KeyRef &key, PushController::Done done = {}, bool leaveOut = false);
    void openPush(fleet::CommandAction action, const QString &product, const QStringList &machines = {}, const fleet::Packages *packages = nullptr,
                  const QString &version = {}, const PushTarget *target = nullptr);
    // A Qt Quick window asks in its own sheet instead of the dialog.
    using Ask = std::function<void(fleet::CommandAction action, const QString &product, const QString &version, const fleet::Packages *packages, const PushTarget &target)>;
    void setAskToSend(Ask ask) { m_askToSend = std::move(ask); }
    PushTarget targetOf(const QString &command) const;
    // Stop, pause or resume a job, or one op on a VM: a command for that one machine, signed once the key is given.
    static BuiltCommand jobCommand(fleet::JobControl::Op op, const QString &command, const QStringList &machines, qint64 lastSerial);
    static BuiltCommand vmCommand(fleet::VmEntry::Op op, const QStringList &vms, const QString &machine, qint64 lastSerial, const QString &snapshot = {});
    // The question before it is signed: what it does and, for a revert or a deleted snapshot, what is lost ("" otherwise).
    static QString vmSummary(const fleet::VmEntry &e, const QString &machineName);
    void vmOp(const QString &machine, fleet::VmEntry::Op op, const QStringList &vms, const QString &snapshot);
    // The jobs one by one, on every machine: "Stop 3 jobs:\nScript (bash) on Lab host\n...". One question for all of them.
    void controlJobs(fleet::JobControl::Op op, const QList<QJsonObject> &jobs);
    void requestPicture(const QString &machine, const QString &vm);
    // `then` runs once there is a key, and not at all when nothing is to be signed.
    void askKey(const SignQuestion &question, std::function<void(const keys::KeyRef &)> then);   // the same for anything else that is signed
    void askWhichKey(fleet::CommandAction action, const QString &summary, const QString &warning, std::function<void(const keys::KeyRef &)> then);
    bool needsTwo(fleet::CommandAction action) const { return fleet::Rights::needsTwo(m_trust->trust(), action); }   // two people sign this
    ServerAccount *serverAccount() const { return m_serverAccount; }
    // Keeps them up to date: where policies go when this server signs, who may sign, and who can read a staged script.
    void follow(Publishing *publishing);
    void follow(RolloutPlans *plans);
    void setAskToSign(SignQuestion::Ask ask) { m_askToSign = std::move(ask); }   // a window's own sheet, instead of the dialog
    // Work that harms nothing and is undone with a click (start or resume a VM, take a snapshot, pause a job, wake, a VM
    // picture) for one machine: with a saved key it is sent without a question. Whatever is not listed is asked about.
    static bool harmless(const fleet::Command &c);
    bool sendsAtOnce(const fleet::Command &c);         // a saved key that can be had, and nothing to ask
    void requestControl(const BuiltCommand &built, const QString &summary, const QString &warning = {}, PushController::Done done = {}, bool ask = false);   // ask: also about harmless work
    // Asks for the key file (the SignDialog); "" = cancelled. Tests replace it; a warning the dialog
    // would ask to confirm is then the summary's second paragraph.
    using KeyPrompt = std::function<QString(const QString &summary, const QString &lastKeyFile)>;
    void setKeyPrompt(KeyPrompt prompt) { m_keyPrompt = std::move(prompt); }
    qint64 lastSerial() const;                         // the highest in use, sent or waiting

    DesktopWindow *openDesktop(const QString &machine, const QString &name);   // one window a machine
    TerminalWindow *openTerminal(const QString &machine, const QString &name);
    // Qt Quick windows for these two instead; then there is no window to return.
    using OpenSession = std::function<void(fleet::CommandAction kind, const QString &machine, const QString &name)>;
    void setOpenSession(OpenSession open) { m_openSession = std::move(open); }

    QJsonObject machineById(const QString &id) const;
    void askHowToWake(const QStringList &machines);
    QString whyNotForget() const;                      // "" for an admin who signed in as a person
    static QString forgetQuestion(const QStringList &names);
    void forget(const QStringList &machines);          // for good; the window has asked
    using Found = std::function<void(const QString &problem, const QStringList &ids, int undetermined)>;
    void findMachines(const QString &where, Found done);   // a condition in the rule language
    // What the server has on one machine: GET /admin/machines/<id>, then the history of each metric.
    void loadMachine(const QString &id, std::function<void(const QJsonObject &)> detail, std::function<void(const QString &metric, const QJsonArray &points)> history);
    void loadFacts(std::function<void(const QJsonArray &machines)> done);   // every machine, with what it reported about itself
    void loadComplianceHistory(const QString &rule, std::function<void(const QJsonArray &days)> done);   // "" = all rules together
    void saveCsv(const QString &path, const std::string &csv);   // readable only by its owner

    // A change on the server, then a refresh or the reason why not.
    void send(const QByteArray &method, const QString &path, const QJsonObject &body, const QString &done);
    // The same for several machines (path + id), and one notice when all have answered: "Forgot 2 of 3. Lobby: ...".
    void sendEach(const QByteArray &method, const QString &path, const QStringList &machines, const QJsonObject &body, const QString &verb, const QString &after = {});

    QJsonArray rules() const { return m_rules; }
    void saveRules(const QJsonArray &rules);           // PUT /admin/rules, then refresh
    void runFix(const QString &rule, const QStringList &machines);

    int needsAttention() const;
    void showNotice(const QString &text, ui_style::Tone tone) { emit notice(text, tone); }

signals:
    void notice(const QString &text, updraft::ui_style::Tone tone);
    void logged(const QString &text, updraft::ui_style::Tone tone);   // for the activity list only
    void notificationRaised(const updraft::notify::Notification &n);
    void statusChanged(bool configured, bool connected, int needsAttention);
    void rulesChanged();
    void machinesTouched();                            // what is shown about a machine may be out of date
    void connecting(const QUrl &server);
    void opened(bool ok, const QString &problem);      // the first answer after connecting
    void serverChosen(const QUrl &url);                // to remember the address; never carries a token

private:
    void connectDesks();
    void onConnection(bool ok, const QString &problem);
    void checkEvents();
    void loadRules();
    void setRules(const QJsonArray &rules);
    void trustChanged();
    std::string account() const;
    void askForKey();                                  // to open encrypted output
    void wake(const fleet::WakePlan &plan);
    void sendAtOnce(const fleet::Command &command, const QString &summary, PushController::Done done);
    void sendSigned(const BuiltCommand &built, const keys::KeyRef &key, PushController::Done done);
    void sendInTurn(std::vector<fleet::Command> commands, const keys::KeyRef &key, PushController::Done done = {});   // each after the one before, so that serials arrive in order; `done` once all are sent
    static QString refusal(int status, const QJsonObject &answer);
    template <class W> W *openSession(fleet::CommandAction kind, QHash<QString, QPointer<W>> &windows, const QString &machine, const QString &name);

    QtFleetClient *m_client;
    DialogHost m_host;
    void tellStatus();
    SessionController *m_session;
    FleetTrust *m_trust;
    ServerAccount *m_serverAccount;
    JoinDesk *m_joinDesk;
    PendingWatcher *m_pending;
    PrivateScripts *m_private;
    FleetSorting *m_sorting;
    ScriptDesk *m_desk = nullptr;
    ResultsDesk *m_resultsDesk = nullptr;
    PushAgain *m_pushAgain = nullptr;
    std::function<QStringList()> m_selected;
    Stage m_stage;
    SignedScripts m_signedScripts;                     // the run-script texts this console signed (it can vouch for those)
    KeyPrompt m_keyPrompt;
    Ask m_askToSend;
    OpenSession m_openSession;
    SignQuestion::Ask m_askToSign;
    keys::KeyRef m_lastKey;                            // which key the last signed control used, offered again
    QSet<QString> m_onTheWay;                          // sent without a question and not answered yet: a second click is not a second command
    qint64 m_lastSent = 0;                             // serial of the last command sent, before the server lists it
    QJsonArray m_rules;
    QHash<QString, QPointer<DesktopWindow>> m_desktops;   // by machine id
    QHash<QString, QPointer<TerminalWindow>> m_terminals;
    int m_lastConnected = -1;                          // -1 unknown, 0 down, 1 up: only changes are told
    bool m_opening = false;
    FleetSnapshot m_baseline;
    bool m_haveBaseline = false, m_gotMachines = false, m_gotCompliance = false, m_gotCommands = false;
};

} // namespace updraft::fleet_ui
