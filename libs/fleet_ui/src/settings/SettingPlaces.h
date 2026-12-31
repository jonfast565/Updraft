// +--------------------------------------------------------------------------------------------------+
// | File:        SettingPlaces.h                                                                     |
// | Description: For whom the fleet can set something: everyone, a category, a group or one machine. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/FleetSettings.h"

#include <QString>
#include <QStringList>

namespace updraft::fleet_ui
{

class ConsoleCore;

// For whom the fleet can set something: everyone, a category, a group or one machine. How each is called and how many
// machines it reaches.
class SettingPlaces
{
public:
    using Place = FleetSettings::Place;

    explicit SettingPlaces(ConsoleCore* core)
        : m_core(core)
    {}

    static QString keyOf(const Place& p) { return p.scope + u':' + p.name; }

    static Place placeOf(const QString& key) { return { key.section(u':', 0, 0), key.section(u':', 1) }; }

    static QString machines(int n); // "3 machines"
    QString nameOf(const Place& p) const;
    int machinesOf(const Place& p) const;
    QStringList reportedGroups() const;

private:
    ConsoleCore* m_core;
};

} // namespace updraft::fleet_ui
