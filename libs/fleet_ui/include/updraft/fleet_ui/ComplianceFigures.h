// +--------------------------------------------------------------------------------------------------+
// | File:        ComplianceFigures.h                                                                 |
// | Description: How many machines keep a rule, as shares.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet_forms/TimeSample.h"
#include "updraft/fleet_ui/Export.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVector>

namespace updraft::fleet_ui
{

// How many machines keep a rule, as shares.
class UPDRAFT_FLEET_UI_EXPORT ComplianceFigures
{
public:
    static double
    passRate(const QJsonObject& rule); // pass / (pass + fail + unknown + excepted), -1 with nothing to judge
    static QString rateText(const QJsonObject& rule); // "75%" or "No data"
    // The "days" of GET /admin/compliance/history as shares that pass, in percent.
    static QVector<TimeSample> samples(const QJsonArray& days);
};

} // namespace updraft::fleet_ui
