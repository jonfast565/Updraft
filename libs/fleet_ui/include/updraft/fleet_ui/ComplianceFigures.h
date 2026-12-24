#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/TimeSample.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QVector>

namespace updraft::fleet_ui {

// How many machines keep a rule, as shares.
class UPDRAFT_FLEET_UI_EXPORT ComplianceFigures {
public:
    static double passRate(const QJsonObject &rule);                 // pass / (pass + fail + unknown + excepted), -1 with nothing to judge
    static QString rateText(const QJsonObject &rule);                // "75%" or "No data"
    // The "days" of GET /admin/compliance/history as shares that pass, in percent.
    static QVector<TimeSample> samples(const QJsonArray &days);
};

// The list of rules with one of them changed. `why` says what was wrong when the result is null.
class UPDRAFT_FLEET_UI_EXPORT RuleList {
public:
    static QJsonArray with(const QJsonArray &rules, const QJsonObject &rule, bool replace, QString *why);
    static QJsonArray without(const QJsonArray &rules, const QString &id);
};

} // namespace updraft::fleet_ui
