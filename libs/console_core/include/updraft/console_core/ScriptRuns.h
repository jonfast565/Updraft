// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptRuns.h                                                                        |
// | Description: The runs of this session, so that running the same thing again on the same one      |
// |              machine need not ask twice.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/console_core/ScriptRunRequest.h"

#include <QHash>
#include <QSet>

namespace updraft::fleet_ui
{

// The runs of this session, so that running the same thing again on the same one machine need not ask twice.
class UPDRAFT_CONSOLE_CORE_EXPORT ScriptRuns
{
public:
    void sent(const QString& command, const ScriptRunRequest& r);
    void results(const QString& command, const QJsonArray& machines); // GET /admin/commands/<id>/machines "machines"
    // True only when exactly this script, with these arguments, checks and limits, already ran on this one machine.
    bool mayRunAgain(const ScriptRunRequest& r) const;

private:
    static QString key(const ScriptRunRequest& r, const QString& machine);
    QHash<QString, ScriptRunRequest> m_sent;
    QSet<QString> m_ran;
};

} // namespace updraft::fleet_ui
