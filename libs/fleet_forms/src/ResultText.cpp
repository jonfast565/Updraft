#include "updraft/fleet_forms/ResultText.h"

#include "updraft/fleet/Vms.h"
#include "updraft/fleet_forms/ApproverText.h"

#include <QHash>
#include <QJsonArray>
#include <QStringList>

namespace updraft::fleet_ui
{

QString ResultText::outcome(const QJsonObject& m)
{
    const QString outcome = m.value(u"outcome").toString();
    const QString code = m.value(u"code").toString();

    const QString install = m.value(u"install").toString();
    if (!install.isEmpty())
    {
        return ResultText::install(install);
    }

    if (!m.value(u"final").toBool() && code == u"started")
    {
        return QStringLiteral("Running");
    }

    if (!m.value(u"final").toBool() && code == u"queued")
    {
        return QStringLiteral("Queued");
    }

    if (!m.value(u"final").toBool() && code == u"paused")
    {
        return QStringLiteral("Paused");
    }

    static const QHash<QString, QString> own
    {
        {
            "scheduled",
            "Scheduled"
        },
        {
            "task-paused",
            "Schedule paused"
        },
        {
            "task-stopped",
            "Schedule stopped"
        },
        {
            "task-ended",
            "Schedule ended"
        },
        {
            "task-missed",
            "Never ran"
        },
        {
            "shown",
            "Shown"
        },
        {
            "not-shown",
            "Not shown"
        }
    };

    if (const auto it = own.constFind(code); it != own.constEnd() && outcome != u"refused")
    {
        return *it;
    }

    if (outcome == u"applied")
    {
        return m.value(u"exit_code").isDouble() ? QStringLiteral("Passed")
                                                : QStringLiteral("Applied"); // a script's checks passed
    }

    if (outcome == u"refused")
    {
        return QStringLiteral("Refused (%1)").arg(ApproverText::refusal(code));
    }

    return code.isEmpty() ? QStringLiteral("Failed") : QStringLiteral("Failed (%1)").arg(code);
}

QString ResultText::checks(const QJsonObject& m)
{
    const QJsonArray checks = m.value(u"checks").toArray();

    if (checks.isEmpty())
    {
        return m.value(u"final").toBool() ? QStringLiteral("none") : QString();
    }

    QStringList failed;

    for (const QJsonValue& c : checks)
    {
        if (!c.toObject().value(u"pass").toBool())
        {
            failed << c.toObject().value(u"name").toString();
        }
    }

    const QString count = QStringLiteral("%1 of %2 passed").arg(checks.size() - failed.size()).arg(checks.size());

    return failed.isEmpty() ? count : QStringLiteral("%1: %2 failed").arg(count, failed.join(QStringLiteral(", ")));
}

// The code of a refused or failed snapshot or copy in words; "" for anything else.
QString ResultText::reason(const QJsonObject& m)
{
    QString why = m.value(u"outcome").toString() == u"applied"
                      ? QString()
                      : QString::fromStdString(fleet::Vms::reason(m.value(u"code").toString().toStdString()));

    if (why.isEmpty())
    {
        return why;
    }

    why[0] = why[0].toUpper();
    return why + u'.';
}

QString ResultText::install(const QString& state)
{
    if (state == u"running")
    {
        return QStringLiteral("Installing");
    }

    if (state == u"paused")
    {
        return QStringLiteral("Paused");
    }

    if (state == u"succeeded")
    {
        return QStringLiteral("Installed");
    }

    if (state == u"rolledback")
    {
        return QStringLiteral("Rolled back");
    }

    if (state == u"held")
    {
        return QStringLiteral("Downloaded, waiting");
    }

    if (state == u"handed-off")
    {
        return QStringLiteral("Restarting to finish");
    }

    return QStringLiteral("Failed");
}

} // namespace updraft::fleet_ui
