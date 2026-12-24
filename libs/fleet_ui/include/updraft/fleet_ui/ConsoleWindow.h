#pragma once
#include "updraft/fleet/WakePlan.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/TrustPanel.h"
#include "updraft/fleet_ui/SavedKeysPanel.h"
#include "updraft/fleet_ui/AccountsPage.h"
#include "updraft/fleet_ui/FleetSettingsPanel.h"
#include "updraft/fleet_ui/JoiningPanel.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/SessionController.h"
#include "updraft/fleet_ui/EmptyState.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/fleet_ui/DesktopWindow.h"
#include "updraft/fleet_ui/TerminalWindow.h"
#include "updraft/fleet_ui/MachinesPage.h"
#include "updraft/fleet_ui/OverviewPage.h"
#include "updraft/fleet_ui/ActivityPage.h"
#include "updraft/fleet_ui/CompliancePage.h"
#include "updraft/fleet_ui/PushAgain.h"
#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/fleet_ui/ResultsDesk.h"
#include "updraft/fleet_ui/CertificateKeeper.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/fleet_ui/RolloutsPage.h"
#include "updraft/fleet_ui/ScriptDesk.h"
#include "updraft/fleet_ui/ScriptsPage.h"
#include "updraft/fleet_ui/SettingsPage.h"
#include "updraft/fleet_ui/SoftwarePage.h"
#include "updraft/packager_ui/PackagerView.h"

#include <QListWidget>
#include <QHash>
#include <QSet>
#include <QMainWindow>
#include <QSettings>
#include <QPointer>
#include <QStackedWidget>
#include <QToolButton>

namespace updraft::fleet_ui {

// The console: a header (brand, server, connection pill, refresh), a banner for connection problems, a sidebar and the
// pages. Pages that arrive in later milestones show an empty state.
class UPDRAFT_FLEET_UI_EXPORT ConsoleWindow : public QMainWindow {
    Q_OBJECT
public:
    enum Page { OverviewIdx, MachinesIdx, SoftwareIdx, RolloutsIdx, ScriptsIdx, ComplianceIdx, ActivityIdx, PackagerIdx, SettingsIdx, AccountsIdx, PageCount };

    explicit ConsoleWindow(QtFleetClient *client, QWidget *parent = nullptr);
    void showPage(Page page);
    // The window's size, page and machines view, and who signed in last: as they were left, and kept again by saveView().
    void restoreView(const QSettings &from);
    void saveView(QSettings &to) const;
    Page currentPage() const { return Page(m_sidebar->currentRow()); }

    OverviewPage *overview() const { return m_overview; }
    MachinesPage *machines() const { return m_machines; }
    SettingsPage *settings() const { return m_settings; }
    void connectWithToken(const QUrl &url, const QByteArray &token);   // the shared admin token
    SoftwarePage *software() const { return m_software; }
    RolloutsPage *rollouts() const { return m_rollouts; }
    CompliancePage *compliance() const { return m_compliance; }
    ScriptsPage *scripts() const { return m_scripts; }
    const SignedScripts &signedScripts() const { return m_signedScripts; }
    ActivityPage *activity() const { return m_activity; }
    SigningDesk *signingDesk() const { return m_signingDesk; }
    CertificateKeeper *certificates() const { return m_certificates; }
    AccountsPage *accounts() const { return m_accounts; }
    QTabWidget *machineTabs() const { return m_machineTabs; }      // the machines, joining, their settings
    JoiningPanel *joining() const { return m_joining; }
    FleetSettingsPanel *machineSettings() const { return m_machineSettings; }
    packager_ui::PackagerView *packager() const { return m_packager; }   // works on this computer, without a server
    SessionController *session() const { return m_session; }   // who is signed in
    void saveCsv(const QString &path, const std::string &csv);   // readable only by its owner
    QPushButton *bannerButton() const { return m_signInAgain; }
    QJsonArray rules() const { return m_rules; }
    QListWidget *sidebar() const { return m_sidebar; }
    QLabel *banner() const { return m_banner; }
    QFrame *bannerFrame() const { return m_bannerFrame; }
    QLabel *pill() const { return m_pill; }

    // Sign `command` with `key` and send it through the server; the result shows in the banner.
    // This is the one place the console signs from; `done` also hears how it went.
    void sendCommand(const fleet::Command &command, const keys::KeyRef &key, PushController::Done done = {}, bool encrypt = false);   // encrypt: a script, for its machines only
    ScriptDesk *scriptDesk() const { return m_desk; }       // the script editor
    ResultsDesk *resultsDesk() const { return m_resultsDesk; }
    void setScriptDrafts(const QString &dir) { m_desk->setDraftsDir(dir); }   // recent files and unsaved text are kept there
    void setMachineKeys(const QString &file) { m_private->setKnownFile(file); }   // shared with updraftctl
    PrivateScripts *privateScripts() const { return m_private; }
    void openPush(fleet::CommandAction action, const QString &product, const QStringList &machines = {}, const fleet::Packages *packages = nullptr,
                  const QString &version = {}, const PushTarget *target = nullptr);
    PushTarget targetOf(const QString &command) const;
    // Stop, pause or resume a job, or one op on a VM: a command for that one machine, signed once the key is given.
    static BuiltCommand jobCommand(fleet::JobControl::Op op, const QString &command, const QStringList &machines, qint64 lastSerial);
    static BuiltCommand vmCommand(fleet::VmEntry::Op op, const QStringList &vms, const QString &machine, qint64 lastSerial, const QString &snapshot = {});
    // The question before it is signed: what it does and, for a revert or a deleted snapshot, what is lost ("" otherwise).
    static QString vmSummary(const fleet::VmEntry &e, const QString &machineName);
    // The jobs one by one, on every machine: "Stop 3 jobs:\nScript (bash) on Lab host\n...". One question for all of them.
    void controlJobs(fleet::JobControl::Op op, const QList<QJsonObject> &jobs);
    void requestPicture(const QString &machine, const QString &vm);
    keys::KeyRef askWhichKey(fleet::CommandAction action, const QString &summary, const QString &warning = {});   // none = not signed
    // Work that harms nothing and is undone with a click (start or resume a VM, take a snapshot, pause a job, wake, a VM
    // picture) for one machine: with a saved key it is sent without a question. Whatever is not listed is asked about.
    static bool harmless(const fleet::Command &c);
    void requestControl(const BuiltCommand &built, const QString &summary, const QString &warning = {}, PushController::Done done = {}, bool ask = false);   // ask: also about harmless work
    // Asks for the key file (the SignDialog); "" = cancelled. Tests replace it; a warning the dialog
    // would ask to confirm is then the summary's second paragraph.
    using KeyPrompt = std::function<QString(const QString &summary, const QString &lastKeyFile)>;
    void setKeyPrompt(KeyPrompt prompt) { m_keyPrompt = std::move(prompt); }
    // The fleet's trust file (Settings): puts names to signatures and knows which actions need two.
    TrustPanel *trustPanel() const { return m_trustPanel; }
    Publishing *publishing() const { return m_publishing; }
    PublishingPanel *publishingPanel() const { return m_publishingPanel; }
    SavedKeysPanel *savedKeys() const { return m_savedKeys; }
    PendingWatcher *pendingWatcher() const { return m_pendingWatcher; }
    DesktopWindow *openDesktop(const QString &machine, const QString &name);   // one window a machine
    TerminalWindow *openTerminal(const QString &machine, const QString &name);
    void saveRules(const QJsonArray &rules);   // PUT /admin/rules, then refresh
    void showNotice(const QString &text, ui_style::Tone tone);

    void handleAction(const QString &action);   // "page:machines" etc., from a clicked notification or the tray
    void setNotifier(notify::Notifier *notifier);   // adds the Notifications section to Settings
    void setRolloutPlans(const QString &dir);       // staged rollouts, kept in `dir`, on the Rollouts page
    RolloutPlans *rolloutPlans() const { return m_plans; }
    int needsAttention() const;

signals:
    void notificationRaised(const updraft::notify::Notification &n);
    void statusChanged(bool configured, bool connected, int needsAttention);
    void serverChosen(const QUrl &url);   // the user connected: the app remembers the address (never a token)

protected:
    void changeEvent(QEvent *e) override;

private:
    void buildSidebar();
    void connectDesks();
    void chooseSharedResults(const QStringList &machines);
    void connectClient();
    void connectSession();
    void connectJoining();
    void offerSettingsPlaces();
    void applyStyle();
    void onConnection(bool ok, const QString &problem);
    void describeLine();
    void refreshOverview();
    void checkEvents();
    void raise(const notify::Notification &n);
    void showDetail(const QString &id);
    void findMachines(const QString &where);
    void editAbout(const QStringList &ids);
    void loadHistory(const QString &rule);   // "" = all rules together, for the overview
    void except(const QString &rule, const QStringList &machines);
    void endException(const QString &rule, const QStringList &machines);
    void forget(const QStringList &machines);
    // The same request for several machines (path + id), and one notice when all have answered: "Forgot 2 of 3. Lobby: ...".
    void sendEach(const QByteArray &method, const QString &path, const QStringList &machines, const QJsonObject &body, const QString &verb, const QString &after = {});
    static QString refusal(int status, const QJsonObject &answer);
    void askExport(const QString &name, const std::string &csv);
    void askHowToWake(const QStringList &ids);
    void wake(const fleet::WakePlan &plan);
    void send(const QByteArray &method, const QString &path, const QJsonObject &body, const QString &done);   // then refreshes, or says why not
    QJsonObject machineById(const QString &id) const;
    void sendInTurn(std::vector<fleet::Command> commands, const keys::KeyRef &key);   // each after the one before, so that serials arrive in order
    void loadRules();
    void connectKeys();
    void trustChanged();
    void connectCertificates();
    void askWhetherItSigns();
    void choosePlace();
    bool needsTwo(fleet::CommandAction action) const { return fleet::Rights::needsTwo(m_trustPanel->trust(), action); }
    std::string account() const;
    qint64 lastSerial() const;   // the highest in use, sent or waiting
    void editRule(const QString &id);   // empty id = a new rule
    QWidget *placeholder(ui_style::Glyph glyph, const QString &title, const QString &text);

    QtFleetClient *m_client;
    QListWidget *m_sidebar;
    QStackedWidget *m_pages, *m_overviewHost;
    OverviewPage *m_overview;
    MachinesPage *m_machines;
    SettingsPage *m_settings;
    SoftwarePage *m_software;
    RolloutsPage *m_rollouts;
    ScriptsPage *m_scripts;
    RolloutPlans *m_plans = nullptr;
    SignedScripts m_signedScripts;   // the run-script texts this console signed (it can vouch for those)
    TrustPanel *m_trustPanel;
    SavedKeysPanel *m_savedKeys = nullptr;
    Publishing *m_publishing = nullptr;
    PublishingPanel *m_publishingPanel = nullptr;
    PendingWatcher *m_pendingWatcher = nullptr;
    JobsWatcher *m_jobsWatcher = nullptr;
    ScriptOutputWatcher *m_scriptWatcher = nullptr;
    InstallLogWatcher *m_installWatcher = nullptr;
    void setRules(const QJsonArray &rules);
    void runFix(const QString &rule, const QStringList &machines);
    void askForKey();   // to open encrypted output
    PrivateScripts *m_private = nullptr;
    PushAgain *m_pushAgain = nullptr;
    ScriptDesk *m_desk = nullptr;
    ResultsDesk *m_resultsDesk = nullptr;
    CompliancePage *m_compliance;
    ActivityPage *m_activity;
    packager_ui::PackagerView *m_packager;
    SessionController *m_session;
    QString m_serverAccount;   // the fleet server's own, "" when it signs nothing
    SigningDesk *m_signingDesk;
    CertificateKeeper *m_certificates;
    AccountsPage *m_accounts;
    JoinDesk *m_joinDesk;
    JoiningPanel *m_joining;
    FleetSettingsPanel *m_machineSettings;
    QTabWidget *m_machineTabs = new QTabWidget;
    QPushButton *m_signInAgain;
    int m_lastConnected = -1;   // -1 unknown, 0 down, 1 up: the activity log notes changes only
    QJsonArray m_rules;
    KeyPrompt m_keyPrompt;
    Page m_startPage = OverviewIdx;   // shown at the first connection
    keys::KeyRef m_lastKey;   // which key the last signed control used, offered again
    QSet<QString> m_onTheWay;   // sent without a question and not answered yet: a second click is not a second command
    qint64 m_lastSent = 0;      // serial of the last command sent, before the server lists it
    void sendAtOnce(const fleet::Command &command, const QString &summary, PushController::Done done);
    bool sendsAtOnce(const fleet::Command &c);   // a saved key that can be had, and nothing to ask
    ui_style::Tone m_bannerTone = ui_style::Tone::Danger;
    bool m_bannerIsConnection = false;   // the banner shows a connection problem (it goes when the server answers)
    EmptyState *m_notConnected;
    QLabel *m_banner, *m_pill, *m_server;
    QFrame *m_bannerFrame, *m_pillFrame;
    int m_pillTone = 0;
    QToolButton *m_refresh;
    template <class W> W *openSession(QHash<QString, QPointer<W>> &windows, const QString &machine, const QString &name);
    QHash<QString, QPointer<DesktopWindow>> m_desktops;   // by machine id
    QHash<QString, QPointer<TerminalWindow>> m_terminals;
    bool m_pendingConnect = false;
    FleetSnapshot m_baseline;
    bool m_haveBaseline = false, m_gotMachines = false, m_gotCompliance = false, m_gotCommands = false;
};

} // namespace updraft::fleet_ui
