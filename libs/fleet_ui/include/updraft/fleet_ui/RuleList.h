// +--------------------------------------------------------------------------------------------------+
// | File:        RuleList.h                                                                          |
// | Description: The list of rules with one of them changed.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace updraft::fleet_ui
{

// The list of rules with one of them changed. `why` says what was wrong when the result is null.
class UPDRAFT_FLEET_UI_EXPORT RuleList
{
public:
    static QJsonArray with(const QJsonArray& rules, const QJsonObject& rule, bool replace, QString* why);
    static QJsonArray without(const QJsonArray& rules, const QString& id);
};

} // namespace updraft::fleet_ui
