// +--------------------------------------------------------------------------------------------------+
// | File:        SelectorModel.h                                                                     |
// | Description: What a fleet::MachineSelector can go by, in one list to tick: host groups, values   |
// |              of categories, tags, smart groups and single machines.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/MachineSelector.h"
#include "updraft/fleet_forms/Export.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/RowsModel.h"

namespace updraft::fleet_ui
{

// What a fleet::MachineSelector can go by, in one list to tick: host groups, values of categories, tags, smart groups
// and single machines.
class UPDRAFT_FLEET_FORMS_EXPORT SelectorModel : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by AssignForm")
    Q_PROPERTY(updraft::quick_style::RowsModel* rows READ rows CONSTANT FINAL) // group, text, ticked: those shown
    Q_PROPERTY(QString search READ search WRITE setSearch NOTIFY changed FINAL)
    Q_PROPERTY(int count READ count NOTIFY changed FINAL) // ticked, shown or not
    Q_PROPERTY(int total READ total NOTIFY changed FINAL)
    Q_PROPERTY(QString text READ text NOTIFY changed FINAL) // what is ticked, in words
public:
    using Part = fleet::MachineSelector::Part;
    explicit SelectorModel(QObject* parent = nullptr);
    void offer(const QJsonArray& machines, const FleetSorting& sorting); // what is ticked stays, unless it is gone
    void choose(const Part& part);
    Part part() const;
    static QString said(const Part& part, const QJsonArray& machines,
                        const FleetSorting& sorting); // "Host group lab, Kiosk", for any selector

    RowsModel* rows() { return &m_rows; }

    QString search() const { return m_search; }

    void setSearch(const QString& s);

    int count() const { return int(m_on.size()); }

    int total() const { return int(m_all.size()); }

    QString text() const;
    Q_INVOKABLE void toggle(const QString& key);

signals:
    void changed();

private:
    struct One
    {
        QString key;
        QString group;
        QString text;
    };

    static QString q(const std::string& s);

    static QList<One> known(const QJsonArray& machines, const FleetSorting& sorting);
    static QString counted(const QString& name, int count);
    // The values of the categories; their tags are taken out of `tags`, which has how many machines have each.
    static QList<One> ofCategories(const FleetSorting& sorting, QMap<QString, int>* tags);
    static QList<One> ofCounts(const QString& prefix, const QString& group, const QMap<QString, int>& counts);
    static QList<One> ofMachines(const QJsonArray& machines); // by name
    static QStringList keysOf(const Part& part);
    static QString words(const QStringList& names);
    void put();
    QList<One> m_all;
    QStringList m_on;
    RowsModel m_rows;
    QString m_search;
};

} // namespace updraft::fleet_ui
