// +--------------------------------------------------------------------------------------------------+
// | File:        MachinesModel.h                                                                     |
// | Description: One row per machine from GET /admin/machines.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"
#include "updraft/ui_style/Theme.h"

#include <QAbstractTableModel>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>

#include <functional>

namespace updraft::fleet_ui
{

// One row per machine from GET /admin/machines.
class UPDRAFT_FLEET_FORMS_EXPORT MachinesModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    enum Column
    {
        Name,
        Status,
        Platform,
        Groups,
        Tags,
        Software,
        LastSeen,
        Compliance,
        ColumnCount
    };

    enum Role
    {
        IdRole = Qt::UserRole + 1,
        ToneRole,
        SortRole,
        PresenceRole,
        GroupsRole,
        TagsRole,
        NoteRole,
        ComputerRole,
        // the columns of a row, for a list that has none
        NameText,
        StatusTone,
        GroupsText,
        TagsText,
        SoftwareText,
        LastSeenText,
        SeenAtText,
        ComplianceText,
        ComplianceTone,
        LastRole
    };

    explicit MachinesModel(QObject* parent = nullptr)
        : QAbstractTableModel(parent)
    {}

    void setMachines(const QJsonArray& machines);
    void update(const QJsonArray& machines); // the same, but what stays the same stays in place

    QJsonObject machineAt(int row) const
    {
        return row >= 0 && row < m_rows.size() ? m_rows.at(row).toObject() : QJsonObject();
    }

    int rowOfId(const QString& id) const;
    QString searched(int row) const; // in small letters

    // How tags are said: a category's value by its name. Set once; named() when the names have changed.
    void setTagNames(std::function<QStringList(const QStringList& tags)> names) { m_tagNames = std::move(names); }

    void named();

    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }

    int columnCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : ColumnCount; }

    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation o, int role) const override;

    QHash<int, QByteArray> roleNames() const override;

    // Pieces of the display, public so pages and tests share them.
    static QStringList tagsOf(const QJsonArray& machines); // every tag in use, sorted
    static QString displayName(const QJsonObject& m);
    static QString relativeTime(const QDateTime& when, const QDateTime& now);
    static QString seenAt(const QJsonObject& m); // to the second, "" for never
    static QString softwareText(const QJsonObject& m);
    static QString complianceText(const QJsonObject& m);
    static ui_style::Tone presenceTone(const QString& presence);
    static ui_style::Tone complianceTone(const QJsonObject& m);

private:
    QString display(const QJsonObject& m, int column) const;
    static QVariant toolTip(const QJsonObject& machine, int column);
    QVariant sortValue(const QJsonObject& machine, int column) const;
    static ui_style::Tone columnTone(const QJsonObject& machine, int column);
    void appendNew(const QJsonArray& machines, QHash<QString, QJsonObject> added); // added: by id
    void forget();
    QJsonArray m_rows;
    mutable QHash<QString, int> m_rowOf; // both by id, made when they are asked for
    mutable QHash<QString, QString> m_texts;
    std::function<QStringList(const QStringList&)> m_tagNames;
};

} // namespace updraft::fleet_ui
