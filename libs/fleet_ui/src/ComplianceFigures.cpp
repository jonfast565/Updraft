#include "updraft/fleet_ui/ComplianceFigures.h"

#include <QDate>
#include <QJsonValue>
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
    const int pass = r.value(u"pass").toInt();
    const int total = pass + r.value(u"fail").toInt() + r.value(u"unknown").toInt() + r.value(u"excepted").toInt();

    return total == 0 ? -1.0 : double(pass) / total;
}

QString ComplianceFigures::rateText(const QJsonObject& r)
{
    const double currentPassRate = passRate(r);

    return currentPassRate < 0 ? QStringLiteral("No data") : QStringLiteral("%1%").arg(qRound(currentPassRate * 100));
}

} // namespace updraft::fleet_ui
