#pragma once
#include "updraft/fleet_ui/Export.h"
#include <QSet>
#include <QSortFilterProxyModel>

namespace updraft::fleet_ui {

// Search text plus removable filters (presence, host group). Sorts on MachinesModel::SortRole.
class UPDRAFT_FLEET_UI_EXPORT MachineFilterModel : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit MachineFilterModel(QObject *parent = nullptr);
    void setText(const QString &text);
    void setPresence(const QString &presence);   // "" = any
    void setGroup(const QString &group);         // "" = any
    QStringList activeFilters() const;           // "Status: Stale", "Group: lab": what the page shows as chips

protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override;

private:
    QString m_text, m_presence, m_group;
};

} // namespace updraft::fleet_ui
