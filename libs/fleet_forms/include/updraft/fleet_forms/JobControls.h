// +--------------------------------------------------------------------------------------------------+
// | File:        JobControls.h                                                                       |
// | Description: Which of stop, pause and resume a job (a row of GET /admin/jobs) can be asked for,  |
// |              from what its machine last said.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/JobControl.h"
#include "updraft/fleet_forms/Export.h"

#include <QJsonObject>
#include <QList>
#include <QString>

namespace updraft::fleet_ui
{

// Which of stop, pause and resume a job (a row of GET /admin/jobs) can be asked for, from what its machine last said.
// The agent decides in the end and refuses with a reason what it cannot do safely; this only leaves out what cannot
// apply.
class UPDRAFT_FLEET_FORMS_EXPORT JobControls
{
public:
    struct Allowed
    {
        bool stop = false;
        bool pause = false;
        bool resume = false;
        QString note; // why some are not offered, for the row under the buttons
    };

    static Allowed of(const QJsonObject& job);
    static QList<QJsonObject> fit(fleet::JobControl::Op op, const QList<QJsonObject>& jobs); // those `op` can apply to
    static bool
    standsForRuns(const QJsonObject& job);         // the schedule itself, whatever became of it: only its runs print
    static bool scheduled(const QJsonObject& job); // a script that still has times to run at
    static bool ended(const QJsonObject& job);
    static bool paused(const QJsonObject& job);
    static QString describe(const QJsonObject& job); // "Script (bash)", "Install acme 2.1.0"
    static QString opText(fleet::JobControl::Op op); // "Stop", "Pause", "Resume"
private:
    static Allowed anyTime(const QJsonObject& job);
    static Allowed whileWaiting(const QJsonObject& job);
    static Allowed onlyStop(const QJsonObject& job);
    static Allowed neverForVms(const QJsonObject& job);
};

} // namespace updraft::fleet_ui
