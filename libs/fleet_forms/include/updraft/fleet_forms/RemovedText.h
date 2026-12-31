// +--------------------------------------------------------------------------------------------------+
// | File:        RemovedText.h                                                                       |
// | Description: What the pages say about data the fleet server no longer keeps, so that it reads as |
// |              neither an error nor an empty log.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/Export.h"

#include <QJsonObject>
#include <QString>

namespace updraft::fleet_ui
{

// What the pages say about data the fleet server no longer keeps, so that it reads as neither an error nor an empty
// log.
class UPDRAFT_FLEET_FORMS_EXPORT RemovedText
{
public:
    // "The output was removed after 30 days." for an answer's "removed"; "" when nothing was removed.
    static QString note(const QJsonObject& answer, const QString& what);
    // The Output column of a job, machine or install: its size, or "Removed".
    static QString size(const QJsonObject& entry);
    // "Finished jobs are removed after 60 days." for a list's "kept_days"; "" when they are kept forever.
    static QString kept(const QJsonObject& answer, const QString& what);
};

} // namespace updraft::fleet_ui
