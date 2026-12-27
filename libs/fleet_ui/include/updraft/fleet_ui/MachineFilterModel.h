// +--------------------------------------------------------------------------------------------------+
// | File:        MachineFilterModel.h                                                                |
// | Description: Search text plus removable filters (presence, host group).                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QSet>
#include <QSortFilterProxyModel>

#include <optional>

namespace updraft::fleet_ui
{

// Search text plus removable filters (presence, host group). Sorts on MachinesModel::SortRole.
class UPDRAFT_FLEET_UI_EXPORT MachineFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT
public:
    explicit MachineFilterModel(QObject* parent = nullptr);
    void setText(const QString& text);
    void setPresence(const QString& presence); // "" = any
    void setGroup(const QString& group);       // "" = any
    void setTag(const QString& tag);           // "" = any

    struct Value
    {
        QStringList tags;
        bool none = false;
        bool operator==(const Value&) const = default;
    }; // of one category: it has one of these, or none of them

    void setValues(QList<Value> all);                  // every one has to hold
    void setMatches(std::optional<QSet<QString>> ids); // only these machines; nullopt = any

protected:
    bool filterAcceptsRow(int row, const QModelIndex& parent) const override;

private:
    QString m_text;
    QString m_presence;
    QString m_group;
    QString m_tag;
    QList<Value> m_values;
    std::optional<QSet<QString>> m_matches;
};

} // namespace updraft::fleet_ui
