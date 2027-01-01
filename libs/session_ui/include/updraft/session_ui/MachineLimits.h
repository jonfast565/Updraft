// +--------------------------------------------------------------------------------------------------+
// | File:        MachineLimits.h                                                                     |
// | Description: Why a machine's system can't do something, as the machine said (fleet::Abilities),  |
// |              in the console's words.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/CommandAction.h"
#include "updraft/session_ui/Export.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace updraft::fleet_ui
{

// Why a machine's system can't do something, as the machine said (fleet::Abilities), in the console's words. The
// console offers nothing that is in there, and says this beside it. A machine that said nothing is never in the way.
class UPDRAFT_SESSION_UI_EXPORT MachineLimits
{
    Q_DECLARE_TR_FUNCTIONS(MachineLimits)
public:
    static QString why(const QJsonObject& machine, fleet::CommandAction a); // a sentence, "" = nothing known against it

    // For a session in which one side didn't understand the other: which of them is older, and so to be updated.
    // "" = both have the same version, or the machine told none.
    static QString older(const QJsonObject& machine, const QString& name, const QString& here);
};

} // namespace updraft::fleet_ui
