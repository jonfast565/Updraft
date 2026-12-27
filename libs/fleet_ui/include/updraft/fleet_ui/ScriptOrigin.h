// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptOrigin.h                                                                      |
// | Description: Whose text a job's script is, and what the server says about it (GET                |
// |              /admin/commands/<id>/script).                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Script.h"
#include "updraft/fleet_ui/ApprovedScripts.h"
#include "updraft/fleet_ui/Export.h"

#include <QJsonObject>
#include <QString>

#include <optional>

namespace updraft::fleet_ui
{

// Whose text a job's script is, and what the server says about it (GET /admin/commands/<id>/script).
class UPDRAFT_FLEET_UI_EXPORT ScriptOrigin
{
public:
    enum class Source
    {
        None,
        Console,
        Server,
        Mismatch
    };
    static Source of(const QJsonObject& answer, const std::optional<ApprovedScripts::Entry>& approvedHere);
    static QString text(Source s);
    static QString meta(const QJsonObject& script); // "bash · 2 arguments · timeout 30 min · checks: exit0, log"
    static fleet::Script script(const QJsonObject& script); // the "script" of the answer
};

} // namespace updraft::fleet_ui
