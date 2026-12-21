#pragma once
#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/fleet_ui/EmptyState.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/ui_style/Notifier.h"
#include "updraft/fleet_ui/MachinesPage.h"
#include "updraft/fleet_ui/OverviewPage.h"
#include "updraft/fleet_ui/ActivityPage.h"
#include "updraft/fleet_ui/CompliancePage.h"
#include "updraft/fleet_ui/PushDialog.h"
#include "updraft/fleet_ui/RolloutsPage.h"
#include "updraft/fleet_ui/ScriptsPage.h"
#include "updraft/fleet_ui/SettingsPage.h"
#include "updraft/fleet_ui/SoftwarePage.h"

#include <QListWidget>
#include <QMainWindow>
#include <QStackedWidget>
#include <QToolButton>

namespace updraft::fleet_ui {

// The console: a header (brand, server, connection pill, refresh), a banner for connection problems, a sidebar and the
// pages. Pages that arrive in later milestones show an empty state.
class UPDRAFT_FLEET_UI_EXPORT ConsoleWindow : public QMainWindow {
    Q_OBJECT
public:
    enum Page { OverviewIdx, MachinesIdx, SoftwareIdx, RolloutsIdx, ScriptsIdx, ComplianceIdx, ActivityIdx, SettingsIdx, PageCount };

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
    QJsonArray rules() const { return m_rules; }
    QListWidget *sidebar() const { return m_sidebar; }
    QLabel *banner() const { return m_banner; }
    QFrame *bannerFrame() const { return m_bannerFrame; }
    QLabel *pill() const { return m_pill; }

    // Sign `command` with the key in `keyFile` and send it through the server; the result shows in the banner.
    void sendCommand(const fleet::Command &command, const QString &keyFile);
    void openPush(fleet::CommandAction action, const QString &product, const QStringList &machines = {});
    void saveRules(const QJsonArray &rules);   // PUT /admin/rules, then refresh
    void showNotice(const QString &text, ui_style::Tone tone);

    void handleAction(const QString &action);   // "page:machines" etc., from a clicked notification or the tray
    void setNotifier(notify::Notifier *notifier);   // adds the Notifications section to Settings
    int needsAttention() const;

signals:
    void notificationRaised(const updraft::notify::Notification &n);
    void statusChanged(bool configured, bool connected, int needsAttention);
    void serverChosen(const QUrl &url, const QString &token);   // the user connected: the app stores it

protected:
    void changeEvent(QEvent *e) override;

private:
    void buildSidebar();
    void connectClient();
    void applyStyle();
    void onConnection(bool ok, const QString &problem);
    void onConnect(const QUrl &url, const QByteArray &token);
    void refreshOverview();
    void checkEvents();
    void raise(const notify::Notification &n);
    void showDetail(const QString &id);
    void loadRules();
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
    SignedScripts m_signedScripts;   // the run-script texts this console signed (it can vouch for those)
    JobsWatcher *m_jobsWatcher = nullptr;
    ScriptOutputWatcher *m_scriptWatcher = nullptr;
    InstallLogWatcher *m_installWatcher = nullptr;
    CompliancePage *m_compliance;
    ActivityPage *m_activity;
    int m_lastConnected = -1;   // -1 unknown, 0 down, 1 up: the activity log notes changes only
    QJsonArray m_rules;
    ui_style::Tone m_bannerTone = ui_style::Tone::Danger;
    EmptyState *m_notConnected;
    QLabel *m_banner, *m_pill, *m_server;
    QFrame *m_bannerFrame, *m_pillFrame;
    int m_pillTone = 0;
    QToolButton *m_refresh;
    bool m_pendingConnect = false;
    FleetSnapshot m_baseline;
    bool m_haveBaseline = false, m_gotMachines = false, m_gotCompliance = false, m_gotCommands = false;
};

} // namespace updraft::fleet_ui
