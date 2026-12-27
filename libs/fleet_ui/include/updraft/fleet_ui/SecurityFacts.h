// +--------------------------------------------------------------------------------------------------+
// | File:        SecurityFacts.h                                                                     |
// | Description: What one machine reports about its protection settings (agents with                 |
// |              report.posture), each fact in words.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_ui/Export.h"

#include <QJsonObject>
#include <QList>
#include <QString>

#include <utility>

namespace updraft::fleet_ui
{

// What one machine reports about its protection settings (agents with report.posture), each fact in words. It says what
// was reported and never judges it: that is what compliance rules are for.
class UPDRAFT_FLEET_UI_EXPORT SecurityFacts
{
public:
    // What to say about this machine, in order: a name and its value. Empty when it reports none of it.
    static QList<std::pair<QString, QString>> described(const QJsonObject& facts);
    // "On", "3 waiting", "Unknown (no permission)", "Not reported".
    static QString describe(const QString& fact, const QJsonObject& facts);
    static QString namesText(const QString& names);

private:
    static bool applies(const QString& fact, bool macOnly, const QJsonObject& facts);
    static QString unknownText(const QString& reason);
    static QString ageText(double seconds);
};

} // namespace updraft::fleet_ui
