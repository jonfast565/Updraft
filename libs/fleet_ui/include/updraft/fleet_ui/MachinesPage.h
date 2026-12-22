#pragma once
#include "updraft/fleet_ui/EmptyState.h"
#include "updraft/fleet_ui/InstallLogView.h"
#include "updraft/fleet_ui/MachineFilterModel.h"
#include "updraft/fleet_ui/MachinesModel.h"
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
#include <QWidget>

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

signals:
    void detailRequested(const QString &id);
    void selectionChanged(const QStringList &ids);
    void desktopRequested(const QString &id, const QString &name);
    void terminalRequested(const QString &id, const QString &name);
    void runScriptRequested(const QStringList &ids);   // the selected machines, into the script editor
    void resultsRequested(const QStringList &ids);     // of a push the selected machines share
    void scriptsRequested(const QString &id);   // the "Script history" button: that machine's jobs
    void vmPictureRequested(const QString &machine, const QString &vm);
    void vmOpRequested(const QString &machine, fleet::VmEntry::Op op, const QString &vm, const QString &snapshot);

private:
    void rebuildGroups();
    void onSelection();
    void showEmptyOrTable();
    QLineEdit *m_search;
    QComboBox *m_status, *m_group;
    QTableView *m_table;
    MachinesModel *m_model;
    MachineFilterModel *m_proxy;
    EmptyState *m_empty;
    QStackedLayout *m_stack;
    QLabel *m_title, *m_meta, *m_selection;
    QTableWidget *m_findings;
    InstallLogView *m_installLogs;
    TelemetryPanel *m_telemetry;
    SecurityPanel *m_security = new SecurityPanel;
    QPushButton *m_scripts, *m_desktop, *m_terminal;
    QPushButton *m_runScript = new QPushButton(QStringLiteral("Run a script…")), *m_results = new QPushButton(QStringLiteral("Results…"));
    VmPanel *m_vms;
    QString m_current;
};

} // namespace updraft::fleet_ui
