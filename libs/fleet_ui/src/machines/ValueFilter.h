// +--------------------------------------------------------------------------------------------------+
// | File:        ValueFilter.h                                                                       |
// | Description: Which value of each category the list of machines is held to, and what there is to  |
// |              choose from.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace updraft::fleet_ui
{

class FleetSorting;
class MachineList;

// Which value of each category the list of machines is held to, and what there is to choose from.
class ValueFilter
{
public:
    ValueFilter(const FleetSorting* sorting, MachineList* list)
        : m_sorting(sorting),
          m_list(list)
    {}

    // The categories somebody gave values: [{id, name, values: [{tag, text}]}], where the tag is "" for any and "-" for
    // not set.
    QVariantList categories() const;
    QVariantList smartGroups() const; // [{id, name}]

    const QVariantMap& values() const { return m_values; } // category: tag, or "-"

    void setValues(const QVariantMap& values)
    {
        m_values = values;
        apply();
    }

    bool set(const QString& category, const QString& tag); // false: it is that already
    void dropGone();                                       // of categories that are gone
    void apply();
    QString text(const QString& category) const; // "Site: Berlin"

private:
    QStringList tagsOf(const QString& id) const; // of a category

    const FleetSorting* m_sorting;
    MachineList* m_list;
    QVariantMap m_values;
};

} // namespace updraft::fleet_ui
