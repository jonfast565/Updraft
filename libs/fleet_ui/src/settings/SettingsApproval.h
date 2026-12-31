// +--------------------------------------------------------------------------------------------------+
// | File:        SettingsApproval.h                                                                  |
// | Description: What waits for a person's approval: loads it, shows every part of it, and approves  |
// |              exactly what was shown.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/FleetSettings.h"
#include "updraft/fleet_forms/RowsModel.h"
#include "updraft/keys/MachineDesk.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <utility>
#include <vector>

namespace updraft::fleet_ui
{

class ConsoleCore;

// What waits for a person's approval: loads it, shows every part of it, and approves exactly what was shown.
class SettingsApproval : public QObject
{
    Q_OBJECT
public:
    SettingsApproval(ConsoleCore* core, FleetSettings& source, QObject* parent = nullptr);

    RowsModel* rows() { return &m_rows; }

    void ask();     // then wanted()
    void approve(); // exactly what was shown
    void drop();
    QString doubt() const; // names in it that nobody vouched for
    QString rest() const;  // what goes, because it is not listed

    static QList<QVariantMap> describe(const FleetSettings::Waiting& all, const keys::MachineDesk::Names& names);

signals:
    void wanted();
    void done();

private:
    // What it sets, and to what: "Updates: Channel", "stable".
    static std::vector<std::pair<QString, QString>> changesOf(const keys::MachineDesk::Waiting& waiting);
    keys::MachineDesk::Names names() const;

    ConsoleCore* m_core;
    FleetSettings& m_source;
    RowsModel m_rows;
    FleetSettings::Waiting m_shown;
    int m_turn = 0;
};

} // namespace updraft::fleet_ui
