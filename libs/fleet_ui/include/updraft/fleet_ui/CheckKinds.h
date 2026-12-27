// +--------------------------------------------------------------------------------------------------+
// | File:        CheckKinds.h                                                                        |
// | Description: What a check after a script can look at, and how its value stands in a line as      |
// |              PushPlanner::parseChecks reads it.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QList>
#include <QString>

namespace updraft::fleet_ui
{

// What a check after a script can look at, and how its value stands in a line as PushPlanner::parseChecks reads it.
class UPDRAFT_FLEET_UI_EXPORT CheckKinds
{
public:
    struct Kind
    {
        QString id;
        QString label;
        QString hint;
    };

    static QList<Kind> kinds();
    static QString written(const QString& kind, const QString& value); // a value as it stands in a line, and back
    static QString shown(const QString& kind, const QString& value);
};

} // namespace updraft::fleet_ui
