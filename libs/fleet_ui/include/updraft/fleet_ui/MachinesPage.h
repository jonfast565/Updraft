#pragma once
#include "updraft/ui_style/EmptyState.h"
#include "updraft/fleet_ui/InstallLogView.h"
#include "updraft/fleet_ui/MachineFilterModel.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/RuleTextEdit.h"
#include "updraft/fleet_ui/SecurityPanel.h"
#include "updraft/fleet_ui/TelemetryPanel.h"
#include "updraft/fleet_ui/WorkControls.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QStackedLayout>
#include <QTableView>
#include <QTableWidget>
#include <QSettings>
#include <QSplitter>
#include <QTimer>
#include <QWidget>

class QVBoxLayout;

namespace updraft::fleet_ui {

// Searchable, filterable table of machines with an inspector for the selected one.
class UPDRAFT_FLEET_UI_EXPORT MachinesPage : public QWidget {
    Q_OBJECT
public:
    explicit MachinesPage(QWidget *parent = nullptr);
    void setMachines(const QJsonArray &machines);
    void selectMachine(const QString &id);
    // The detail answer of GET /admin/machines/<id>: shown in the inspector if that machine is still the selected one.
    void showDetail(const QJsonObject &detail);
    // The answer of GET /admin/machines/<id>?history=<metric> for the selected machine (the sparklines).
    void showHistory(const QString &id, const QString &metric, const QJsonArray &points);
    // The condition being searched for, "" when there is none or it does not parse. The server judges it: until it has
    // answered, nothing is listed, so nothing can be selected that the condition does not hold for.
    QString condition() const { return m_where; }
    void setMatches(const QStringList &ids, int undetermined);
    void setSearchProblem(const QString &why);
    // The columns, filters and condition, as they are and as they were left; the filters show what they are set to.
    void saveView(QSettings &to) const;
    void restoreView(const QSettings &from);
    QStringList selectedIds() const;
    QString currentId() const { return m_current; }

    QTableView *table() const { return m_table; }
    MachineFilterModel *proxy() const { return m_proxy; }
    MachinesModel *model() const { return m_model; }
    QLabel *inspectorTitle() const { return m_title; }
    QTableWidget *findings() const { return m_findings; }
    QLabel *selectionLabel() const { return m_selection; }
    QLineEdit *search() const { return m_search; }
    QComboBox *statusFilter() const { return m_status; }
    InstallLogView *installLogs() const { return m_installLogs; }
    TelemetryPanel *telemetry() const { return m_telemetry; }
    SecurityPanel *security() const { return m_security; }
    QPushButton *scriptsButton() const { return m_scripts; }
    VmPanel *vms() const { return m_vms; }
    QPushButton *desktopButton() const { return m_desktop; }
    QPushButton *terminalButton() const { return m_terminal; }
    QPushButton *runScriptButton() const { return m_runScript; }
    QPushButton *resultsButton() const { return m_results; }
    QPushButton *pushButton() const { return m_push; }
    QPushButton *tagsButton() const { return m_tagsButton; }
    QPushButton *wakeButton() const { return m_wake; }   // for selected machines that are not online
    QPushButton *exportButton() const { return m_export; }
    QJsonArray shown() const;                             // the machines the table lists now, in its order
    QPushButton *forgetButton() const { return m_forget; }   // there only while every selected machine is offline
    QComboBox *tagFilter() const { return m_tag; }
    QComboBox *groupFilter() const { return m_group; }
    QPushButton *clearFiltersButton() const { return m_clear; }   // there only while a filter hides machines
    QLabel *aboutLabel() const { return m_about; }
    // What is known of each machine's key, by its id ("Vouched for by alex").
    void setStandings(QHash<QString, QString> standings);
    QLabel *standingLabel() const { return m_standing; }
    QPushButton *settingsButton() const { return m_settingsButton; }
    RuleTextEdit *conditionEdit() const { return m_condition; }
    QLabel *matchesLabel() const { return m_matches; }

signals:
    void conditionChanged(const QString &where);       // ask the server; not sent for ""
    void pushRequested(const QStringList &ids);
    void aboutRequested(const QStringList &ids);       // tags, and for one machine its note
    void wakeRequested(const QStringList &ids);
    void exportRequested();
    void forgetRequested(const QStringList &ids);
    void detailRequested(const QString &id);
    void selectionChanged(const QStringList &ids);
    void desktopRequested(const QString &id, const QString &name);
    void terminalRequested(const QString &id, const QString &name);
    void runScriptRequested(const QStringList &ids);   // the selected machines, into the script editor
    void resultsRequested(const QStringList &ids);     // of a push the selected machines share
    void settingsRequested(const QString &id);  // the fleet's settings for that machine
    void scriptsRequested(const QString &id);   // the "Script history" button: that machine's jobs
    void vmPictureRequested(const QString &machine, const QString &vm);
    void vmOpRequested(const QString &machine, fleet::VmEntry::Op op, const QStringList &vms, const QString &snapshot);

private:
    void buildCondition(QVBoxLayout *into);
    void applyCondition();
    void rebuildFilters();
    static void refill(QComboBox *box, const QString &all, QSet<QString> values);   // keeps the choice while it is still there
    void showAbout(const QJsonObject &machine);
    void showStanding();
    void onSelection();
    void showSelection();
    QStringList asleep() const;   // of the selected ones, those that are not online
    void showEmptyOrTable();
    void showHidden();
    void clearFilters();
    void clearInspector();
    bool allOffline() const;      // of the selected ones; false for none
    QLineEdit *m_search;
    QComboBox *m_status, *m_group, *m_tag = new QComboBox;
    QTableView *m_table;
    MachinesModel *m_model;
    MachineFilterModel *m_proxy;
    ui_style::EmptyState *m_empty;
    QStackedLayout *m_stack;
    QLabel *m_title, *m_meta, *m_selection;
    QTableWidget *m_findings;
    InstallLogView *m_installLogs;
    TelemetryPanel *m_telemetry;
    SecurityPanel *m_security = new SecurityPanel;
    QPushButton *m_scripts, *m_desktop, *m_terminal;
    QPushButton *m_runScript = new QPushButton(QStringLiteral("Run a script…")), *m_results = new QPushButton(QStringLiteral("Results…"));
    QPushButton *m_push = new QPushButton(QStringLiteral("Push…")), *m_tagsButton = new QPushButton(QStringLiteral("Tags…"));
    QPushButton *m_wake = new QPushButton(QStringLiteral("Wake…"));
    QPushButton *m_forget = new QPushButton(QStringLiteral("Forget…"));
    QPushButton *m_export = new QPushButton(QStringLiteral("Export…"));
    QPushButton *m_clear = new QPushButton;
    QLabel *m_about = new QLabel, *m_standing = new QLabel;
    QHash<QString, QString> m_standings;
    QPushButton *m_settingsButton = new QPushButton(QStringLiteral("Settings"));
    VmPanel *m_vms;
    RuleTextEdit *m_condition = new RuleTextEdit;
    QLabel *m_matches = new QLabel;
    QSplitter *m_split = nullptr;
    QString m_wantedGroup, m_wantedTag;   // restored before the machines that have them are known
    QTimer m_typing;
    QString m_current, m_where, m_applied;   // m_applied: the text last looked at, whether or not it parsed
};

} // namespace updraft::fleet_ui
