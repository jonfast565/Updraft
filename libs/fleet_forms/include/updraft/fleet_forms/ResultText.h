// +--------------------------------------------------------------------------------------------------+
// | File:        ResultText.h                                                                        |
// | Description: How a command went on one machine, in words: a row of GET                           |
// |              /admin/commands/<id>/machines or GET /admin/jobs.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"

#include <QJsonObject>
#include <QString>

namespace updraft::fleet_ui
{

// How a command went on one machine, in words: a row of GET /admin/commands/<id>/machines or GET /admin/jobs.
class UPDRAFT_FLEET_FORMS_EXPORT ResultText
{
public:
    static QString outcome(const QJsonObject& machine); // "Running", "Passed", "Failed (exit)"
    static QString checks(const QJsonObject& machine);  // "2 of 3 passed: disk FAILED"
    static QString reason(const QJsonObject& machine);  // a snapshot op's refusal or failure in words, or ""
    static QString install(const QString& state);       // "Installing", "Installed", "Failed", "Rolled back"
};

} // namespace updraft::fleet_ui
