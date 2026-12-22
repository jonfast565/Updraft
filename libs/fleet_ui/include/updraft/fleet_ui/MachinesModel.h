#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QAbstractTableModel>
#include <QJsonArray>
#include <QJsonObject>

namespace updraft::fleet_ui {

// One row per machine from GET /admin/machines.
class UPDRAFT_FLEET_UI_EXPORT MachinesModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column { Name, Status, Platform, Groups, Tags, Software, LastSeen, Compliance, ColumnCount };
    enum Role { IdRole = Qt::UserRole + 1, ToneRole, SortRole, PresenceRole, GroupsRole, TagsRole, NoteRole };

    explicit MachinesModel(QObject *parent = nullptr) : QAbstractTableModel(parent) {}
    void setMachines(const QJsonArray &machines);
    QJsonObject machineAt(int row) const { return row >= 0 && row < m_rows.size() ? m_rows.at(row).toObject() : QJsonObject(); }
    int rowOfId(const QString &id) const;

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    int columnCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : ColumnCount; }
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;

    // Pieces of the display, public so pages and tests share them.
    static QString displayName(const QJsonObject &m);
    static QString relativeTime(const QDateTime &when, const QDateTime &now);
    static QString softwareText(const QJsonObject &m);
    static QString complianceText(const QJsonObject &m);
    static ui_style::Tone presenceTone(const QString &presence);
    static ui_style::Tone complianceTone(const QJsonObject &m);

private:
    QVariant display(const QJsonObject &m, int column) const;
    QJsonArray m_rows;
};

} // namespace updraft::fleet_ui
