#include "updraft/fleet_ui/ComplianceFigures.h"

#include <QTimeZone>

#include <cmath>

namespace updraft::fleet_ui
{

QVector<TimeSample> ComplianceFigures::samples(const QJsonArray& days)
{
    QVector<TimeSample> out;

    for (const QJsonValue& v : days)
    {
        const double rate = passRate(v.toObject());
        const QDate day = QDate::fromString(v.toObject().value(u"day").toString(), Qt::ISODate);
        if (rate >= 0 && day.isValid())
        {
            out.append({ day.startOfDay(QTimeZone::UTC), std::round(rate * 1000) / 10 });
        }
    }

    return out;
}

double ComplianceFigures::passRate(const QJsonObject& r)
{
    const int pass = r.value(u"pass").toInt(),
              total = pass + r.value(u"fail").toInt() + r.value(u"unknown").toInt() + r.value(u"excepted").toInt();
    return total == 0 ? -1.0 : double(pass) / total;
}

QString ComplianceFigures::rateText(const QJsonObject& r)
{
    const double p = passRate(r);
    return p < 0 ? QStringLiteral("No data") : QStringLiteral("%1%").arg(qRound(p * 100));
}

QJsonArray RuleList::with(const QJsonArray& rules, const QJsonObject& rule, bool replace, QString* why)
{
    QJsonArray out;
    bool found = false;

    for (const QJsonValue& v : rules)
    {
        if (v.toObject().value(u"id") == rule.value(u"id"))
        {
            found = true;
            out.append(replace ? QJsonValue(rule) : v);
        }
        else
        {
            out.append(v);
        }
    }

    if (found && !replace)
    {
        if (why)
        {
            *why = QStringLiteral("There is already a rule with that id.");
        }

        return {};
    }

    if (!found && replace)
    {
        if (why)
        {
            *why = QStringLiteral("That rule no longer exists.");
        }

        return {};
    }

    if (!found)
    {
        out.append(rule);
    }

    return out;
}

QJsonArray RuleList::without(const QJsonArray& rules, const QString& id)
{
    QJsonArray out;

    for (const QJsonValue& v : rules)
    {
        if (v.toObject().value(u"id").toString() != id)
        {
            out.append(v);
        }
    }

    return out;
}

} // namespace updraft::fleet_ui
