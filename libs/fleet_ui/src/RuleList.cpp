#include "updraft/fleet_ui/RuleList.h"

#include <QJsonValue>
#include <QTimeZone>

#include <cmath>

namespace updraft::fleet_ui
{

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
