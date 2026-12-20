#pragma once
#include "updraft/fleet_ui/EmptyState.h"
#include "updraft/fleet_ui/InstallLogView.h"
#include "updraft/fleet_ui/MachineFilterModel.h"
#include "updraft/fleet_ui/MachinesModel.h"

#include <QComboBox>
#include <QLabel>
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
    QStringList selectedIds() const;

    QTableView *table() const { return m_table; }
    MachineFilterModel *proxy() const { return m_proxy; }
    MachinesModel *model() const { return m_model; }
    QLabel *inspectorTitle() const { return m_title; }
    QTableWidget *findings() const { return m_findings; }
    QLabel *selectionLabel() const { return m_selection; }
    QLineEdit *search() const { return m_search; }
    QComboBox *statusFilter() const { return m_status; }
    InstallLogView *installLogs() const { return m_installLogs; }

signals:
    void detailRequested(const QString &id);
    void selectionChanged(const QStringList &ids);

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
    QString m_current;
};

} // namespace updraft::fleet_ui
