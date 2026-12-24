#pragma once
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/CertificateKeeper.h"
#include "updraft/fleet_ui/FleetSettingsPanel.h"
#include "updraft/fleet_ui/JoiningPanel.h"
#include "updraft/fleet_ui/TrustPanel.h"
#include "updraft/fleet_ui/SavedKeysPanel.h"
#include "updraft/fleet_ui/AccountsPage.h"
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/SessionController.h"
#include "updraft/ui_style/EmptyState.h"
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

    explicit ConsoleWindow(QtFleetClient *client, QWidget *parent = nullptr);   // with a core of its own
    explicit ConsoleWindow(ConsoleCore *core, QWidget *parent = nullptr);
    ConsoleCore *core() const { return m_core; }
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
    const SignedScripts &signedScripts() const { return m_core->signedScripts(); }
    ActivityPage *activity() const { return m_activity; }
    SigningDesk *signingDesk() const { return m_signingDesk; }
    CertificateKeeper *certificates() const { return m_certificates; }
    AccountsPage *accounts() const { return m_accounts; }
    QTabWidget *machineTabs() const { return m_machineTabs; }      // the machines, joining, their settings
    JoiningPanel *joining() const { return m_joining; }
    FleetSettingsPanel *machineSettings() const { return m_machineSettings; }
    packager_ui::PackagerView *packager() const { return m_packager; }   // works on this computer, without a server
    ide_ui::IdeWindow *openIde();                    // a window of its own; made when first needed
    QPushButton *ideButton() const { return m_ideButton; }
    void setIdeSettings(QSettings *settings) { m_ideSettings = settings; }   // before it is first opened; outlives this window
    SessionController *session() const { return m_session; }   // who is signed in
    AccountButton *accountButton() const { return m_accountButton; }
    void saveCsv(const QString &path, const std::string &csv) { m_core->saveCsv(path, csv); }
    QPushButton *bannerButton() const { return m_signInAgain; }
    QJsonArray rules() const { return m_core->rules(); }
    QListWidget *sidebar() const { return m_sidebar; }
    QLabel *banner() const { return m_banner; }
    QFrame *bannerFrame() const { return m_bannerFrame; }
    QLabel *pill() const { return m_pill; }

    // The core's, for what works on this window.
    using KeyPrompt = ConsoleCore::KeyPrompt;
    void sendCommand(const fleet::Command &command, const keys::KeyRef &key, PushController::Done done = {}, bool leaveOut = false) { m_core->sendCommand(command, key, std::move(done), leaveOut); }
    ScriptDesk *scriptDesk() const { return m_core->scriptDesk(); }       // the script editor
    ResultsDesk *resultsDesk() const { return m_core->resultsDesk(); }
    void setScriptDrafts(const QString &dir) { scriptDesk()->setDraftsDir(dir); }   // recent files and unsaved text are kept there
    PrivateScripts *privateScripts() const { return m_core->privateScripts(); }
    void openPush(fleet::CommandAction action, const QString &product, const QStringList &machines = {}, const fleet::Packages *packages = nullptr,
                  const QString &version = {}, const PushTarget *target = nullptr) { m_core->openPush(action, product, machines, packages, version, target); }
    PushTarget targetOf(const QString &command) const { return m_core->targetOf(command); }
    void requestPicture(const QString &machine, const QString &vm) { m_core->requestPicture(machine, vm); }
    void requestControl(const BuiltCommand &built, const QString &summary, const QString &warning = {}, PushController::Done done = {}, bool ask = false) { m_core->requestControl(built, summary, warning, std::move(done), ask); }
    void setKeyPrompt(KeyPrompt prompt) { m_core->setKeyPrompt(std::move(prompt)); }
    DesktopWindow *openDesktop(const QString &machine, const QString &name) { return m_core->openDesktop(machine, name); }
    TerminalWindow *openTerminal(const QString &machine, const QString &name) { return m_core->openTerminal(machine, name); }
    void saveRules(const QJsonArray &rules) { m_core->saveRules(rules); }
    PendingWatcher *pendingWatcher() const { return m_core->pending(); }
    int needsAttention() const { return m_core->needsAttention(); }

    TrustPanel *trustPanel() const { return m_trustPanel; }     // the fleet's root certificate and accounts (Settings)
    Publishing *publishing() const { return m_publishing; }
    PublishingPanel *publishingPanel() const { return m_publishingPanel; }
    SavedKeysPanel *savedKeys() const { return m_savedKeys; }
    void showNotice(const QString &text, ui_style::Tone tone);

    void handleAction(const QString &action);   // "page:machines" etc., from a clicked notification or the tray
    void setNotifier(notify::Notifier *notifier);   // adds the Notifications section to Settings
    void setRolloutPlans(const QString &dir);       // staged rollouts, kept in `dir`, on the Rollouts page
    RolloutPlans *rolloutPlans() const { return m_plans; }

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
    void applyStyle();
    void onConnection(bool ok, const QString &problem);
    void describeLine();
    void refreshOverview();
    void showDetail(const QString &id);
    void findMachines(const QString &where);
    void editAbout(const QStringList &ids);
    void loadHistory(const QString &rule);   // "" = all rules together, for the overview
    void except(const QString &rule, const QStringList &machines);
    void endException(const QString &rule, const QStringList &machines);
    void forget(const QStringList &machines);
    void askExport(const QString &name, const std::string &csv);
    void connectKeys();
    void connectJoining();
    void offerSettingsPlaces();
    void connectCertificates();
    void askWhetherItSigns();
    void choosePlace();
    void trustChanged();
    void editRule(const QString &id);   // empty id = a new rule
    QWidget *placeholder(ui_style::Glyph glyph, const QString &title, const QString &text);

    ConsoleCore *m_core;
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
    TrustPanel *m_trustPanel;
    SavedKeysPanel *m_savedKeys = nullptr;
    Publishing *m_publishing = nullptr;
    PublishingPanel *m_publishingPanel = nullptr;
    JobsWatcher *m_jobsWatcher = nullptr;
    ScriptOutputWatcher *m_scriptWatcher = nullptr;
    InstallLogWatcher *m_installWatcher = nullptr;
    CompliancePage *m_compliance;
    ActivityPage *m_activity;
    packager_ui::PackagerView *m_packager;
    QPushButton *m_ideButton = nullptr;
    QSettings *m_ideSettings = nullptr;
    std::unique_ptr<ide_ui::IdeWindow> m_ide;
    QWidget *packagerPage();
    SessionController *m_session;
    AccountButton *m_accountButton;
    QString m_serverAccount;   // the fleet server's own, "" when it signs nothing
    SigningDesk *m_signingDesk;
    CertificateKeeper *m_certificates;
    AccountsPage *m_accounts;
    JoinDesk *m_joinDesk;
    JoiningPanel *m_joining;
    FleetSettingsPanel *m_machineSettings;
    QTabWidget *m_machineTabs = new QTabWidget;
    QPushButton *m_signInAgain;
    Page m_startPage = OverviewIdx;   // shown at the first connection
    ui_style::Tone m_bannerTone = ui_style::Tone::Danger;
    bool m_bannerIsConnection = false;   // the banner shows a connection problem (it goes when the server answers)
    ui_style::EmptyState *m_notConnected;
    QLabel *m_banner, *m_pill, *m_server;
    QFrame *m_bannerFrame, *m_pillFrame;
    int m_pillTone = 0;
    QToolButton *m_refresh;
};

} // namespace updraft::fleet_ui
