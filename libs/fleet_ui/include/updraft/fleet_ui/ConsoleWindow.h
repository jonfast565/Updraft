#pragma once
#include "updraft/fleet/WakePlan.h"
#include "updraft/fleet_ui/AccountsPage.h"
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
#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/fleet_ui/ResultsDesk.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/fleet_ui/RolloutsPage.h"
#include "updraft/fleet_ui/ScriptDesk.h"
#include "updraft/fleet_ui/ScriptsPage.h"
#include "updraft/fleet_ui/SettingsPage.h"
#include "updraft/fleet_ui/SoftwarePage.h"
#include "updraft/ide_ui/IdeWindow.h"
#include "updraft/packager_ui/PackagerView.h"

#include <QListWidget>
#include <QHash>
#include <QMainWindow>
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
    Page currentPage() const { return Page(m_sidebar->currentRow()); }

    OverviewPage *overview() const { return m_overview; }
    MachinesPage *machines() const { return m_machines; }
    SettingsPage *settings() const { return m_settings; }
    SoftwarePage *software() const { return m_software; }
    RolloutsPage *rollouts() const { return m_rollouts; }
    CompliancePage *compliance() const { return m_compliance; }
    ScriptsPage *scripts() const { return m_scripts; }
    const SignedScripts &signedScripts() const { return m_signedScripts; }
    ActivityPage *activity() const { return m_activity; }
    AccountsPage *accounts() const { return m_accounts; }
    packager_ui::PackagerView *packager() const { return m_packager; }   // works on this computer, without a server
    ide_ui::IdeWindow *openIde();                    // a window of its own; made when first needed
    QPushButton *ideButton() const { return m_ideButton; }
    void setIdeSettings(QSettings *settings) { m_ideSettings = settings; }   // before it is first opened; outlives this window
    SessionController *session() const { return m_session; }   // who is signed in
    void saveCsv(const QString &path, const std::string &csv);   // readable only by its owner
    QPushButton *bannerButton() const { return m_signInAgain; }
    QJsonArray rules() const { return m_rules; }
    QListWidget *sidebar() const { return m_sidebar; }
    QLabel *banner() const { return m_banner; }
    QFrame *bannerFrame() const { return m_bannerFrame; }
    QLabel *pill() const { return m_pill; }

    // Sign `command` with the key in `keyFile` and send it through the server; the result shows in the banner.
    // This is the one place the console signs from; `done` also hears how it went.
    void sendCommand(const fleet::Command &command, const QString &keyFile, PushController::Done done = {}, bool encrypt = false);   // encrypt: a script, for its machines only
    ScriptDesk *scriptDesk() const { return m_desk; }       // the script editor
    ResultsDesk *resultsDesk() const { return m_resultsDesk; }
    void setScriptDrafts(const QString &dir) { m_desk->setDraftsDir(dir); }   // recent files and unsaved text are kept there
    void setMachineKeys(const QString &file) { m_private->setKnownFile(file); }   // shared with updraftctl
    PrivateScripts *privateScripts() const { return m_private; }
    void openPush(fleet::CommandAction action, const QString &product, const QStringList &machines = {}, const fleet::Packages *packages = nullptr);
    // Stop, pause or resume a job, or one op on a VM: a command for that one machine, signed once the key is given.
    static BuiltCommand jobCommand(fleet::JobControl::Op op, const QString &command, const QString &machine, qint64 lastSerial);
    static BuiltCommand vmCommand(fleet::VmEntry::Op op, const QString &vm, const QString &machine, qint64 lastSerial, const QString &snapshot = {});
    // The question before it is signed: what it does and, for a revert or a deleted snapshot, what is lost ("" otherwise).
    static QString vmSummary(const fleet::VmEntry &e, const QString &machineName);
    void requestPicture(const QString &machine, const QString &vm);
    QString askForKeyFile(fleet::CommandAction action, const QString &summary, const QString &warning = {});   // "" = not signed
    void requestControl(const BuiltCommand &built, const QString &summary, const QString &warning = {}, PushController::Done done = {});
    // Asks for the key file (the SignDialog); "" = cancelled. Tests replace it; a warning the dialog
    // would ask to confirm is then the summary's second paragraph.
    using KeyPrompt = std::function<QString(const QString &summary, const QString &lastKeyFile)>;
    void setKeyPrompt(KeyPrompt prompt) { m_keyPrompt = std::move(prompt); }
    // The operators' keys file (Settings): puts names to signatures and knows which actions need two.
    void setKeysFile(const QString &file) { m_keysFile->setFile(file); }
    KeysFileEdit *keysFile() const { return m_keysFile; }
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
    void keysFileChosen(const QString &file);   // the app stores it
    void serverChosen(const QUrl &url);   // the user connected: the app remembers the address (never a token)

protected:
    void changeEvent(QEvent *e) override;

private:
    void buildSidebar();
    void connectDesks();
    void chooseSharedResults(const QStringList &machines);
    void connectClient();
    void connectSession();
    void applyStyle();
    void onConnection(bool ok, const QString &problem);
    void describeLine();
    void onConnect(const QUrl &url, const QByteArray &token);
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
    void loadRules();
    void connectKeys();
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
    KeysFileEdit *m_keysFile;
    PendingWatcher *m_pendingWatcher = nullptr;
    JobsWatcher *m_jobsWatcher = nullptr;
    ScriptOutputWatcher *m_scriptWatcher = nullptr;
    InstallLogWatcher *m_installWatcher = nullptr;
    void setRules(const QJsonArray &rules);
    void runFix(const QString &rule, const QStringList &machines);
    void askForKey();   // to open encrypted output
    PrivateScripts *m_private = nullptr;
    ScriptDesk *m_desk = nullptr;
    ResultsDesk *m_resultsDesk = nullptr;
    CompliancePage *m_compliance;
    ActivityPage *m_activity;
    packager_ui::PackagerView *m_packager;
    QPushButton *m_ideButton = nullptr;
    QSettings *m_ideSettings = nullptr;
    std::unique_ptr<ide_ui::IdeWindow> m_ide;
    QWidget *packagerPage();
    SessionController *m_session;
    AccountsPage *m_accounts;
    QPushButton *m_signInAgain;
    int m_lastConnected = -1;   // -1 unknown, 0 down, 1 up: the activity log notes changes only
    QJsonArray m_rules;
    KeyPrompt m_keyPrompt;
    QString m_lastKeyFile;   // the key file the last signed control used, offered again (only its path is kept)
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
