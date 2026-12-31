// +--------------------------------------------------------------------------------------------------+
// | File:        SettingStands.h                                                                     |
// | Description: How the kept settings of the operating system stand on the machines of a place.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SettingPlaces.h"
#include "updraft/base/Json.h"
#include "updraft/console_core/FleetSettings.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/model/SettingsSchema.h"
#include "updraft/model/SystemReport.h"

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QVariantMap>

#include <string>
#include <vector>

namespace updraft::fleet_ui
{

class ConsoleCore;

// How the kept settings of the operating system stand on the machines of a place.
class SettingStands
{
public:
    using Place = SettingPlaces::Place;

    SettingStands(ConsoleCore* core, const FleetSettings& source);

    RowsModel* rows() { return &m_rows; }

    // Each entry of a setting with how many machines have it, then the first machines where it should be otherwise.
    void show(const Place& place, const std::string& path);
    // A setting of the operating system, while nothing says that they are kept: it does nothing.
    bool asleep(const Place& place, const SettingsSchema::Entry& e, const base::Json& here,
                const base::Json& everyone) const;
    QString note(const Place& place, const std::string& path) const; // "" = all of it is in place, or nobody said

private:
    struct Stand
    {
        QString machine;
        SystemReport::States states;
    };

    static bool covers(const Place& place, const QJsonObject& machine);
    std::vector<Stand> of(const Place& place, const std::string& path) const; // on this place's machines
    static int tone(bool wrong, bool fine);
    static QList<QVariantMap> entries(const std::vector<Stand>& stands, bool one);
    QList<QVariantMap> machines(const std::vector<Stand>& stands) const;
    static void shorten(QList<QVariantMap>* rows, const QString& key); // to the first few, and how many more

    ConsoleCore* m_core;
    const FleetSettings& m_source;
    RowsModel m_rows;
};

} // namespace updraft::fleet_ui
