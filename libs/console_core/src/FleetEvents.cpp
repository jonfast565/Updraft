#include "updraft/console_core/FleetEvents.h"

#include "updraft/console_core/FleetSnapshot.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/SentCommand.h"
#include "updraft/ui_style/Notifier.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using notify::Notification;
using notify::Notifier;
using notify::Severity;

bool FleetEvents::down(const QString& p)
{
    return p == u"Stale" || p == u"Offline";
}

QStringList FleetEvents::namesOf(const FleetSnapshot& s, QStringList ids)
{
    ids.sort();

    QStringList out;

    for (const QString& id : ids)
    {
        out << s.names.value(id, id.left(8));
    }

    return out;
}

FleetSnapshot FleetEvents::snapshot(const QJsonArray& machines, const QJsonObject& compliance,
                                    const QJsonArray& commands)
{
    FleetSnapshot snapshot;

    for (const QJsonValue& v : machines)
    {
        const QJsonObject object = v.toObject();

        snapshot.presence.insert(object.value(u"id").toString(), object.value(u"presence").toString());
        snapshot.names.insert(object.value(u"id").toString(), MachinesModel::displayName(object));
    }

    for (const QJsonValue& r : compliance.value(u"rules").toArray())
    {
        const QJsonObject rule = r.toObject();

        snapshot.ruleTitles.insert(rule.value(u"id").toString(), rule.value(u"title").toString());

        for (const QJsonValue& f : rule.value(u"failing").toArray())
        {
            snapshot.failing.insert(f.toObject().value(u"machine").toString() + u'|' + rule.value(u"id").toString());
        }
    }

    for (const QJsonValue& v : commands)
    {
        const QJsonObject object = v.toObject();
        if (SentCommand::tripped(object))
        {
            snapshot.trippedCommands.insert(object.value(u"id").toString(), SentCommand::describe(object));
        }
    }

    return snapshot;
}

QList<Notification> FleetEvents::diff(const FleetSnapshot& before, const FleetSnapshot& after)
{
    QList<Notification> out;

    presenceEvents(before, after, &out);
    complianceEvents(before, after, &out);
    rolloutEvents(before, after, &out);
    return out;
}

void FleetEvents::presenceEvents(const FleetSnapshot& a, const FleetSnapshot& b, QList<Notification>* out)
{
    QStringList stopped;
    QStringList back;

    for (auto it = b.presence.cbegin(); it != b.presence.cend(); ++it)
    {
        const auto was = a.presence.constFind(it.key());

        if (was == a.presence.constEnd())
        {
            continue; // new machine
        }

        if (*was == u"Online" && down(it.value()))
        {
            stopped << it.key();
        }
        else if (down(*was) && it.value() == u"Online")
        {
            back << it.key();
        }
    }

    const auto add =
        [&](const QStringList& ids, const QString& one, const QString& many, const QString& kind, Severity sev)
    {
        if (ids.isEmpty())
        {
            return;
        }

        QStringList sorted = ids;

        sorted.sort();

        const QStringList names = namesOf(b, ids);

        out->append(
        {
            kPresence, kind + u':' + sorted.join(u','),
            Notifier::groupedTitle(int(ids.size()), one.arg(names.first()), many), Notifier::nameList(names), sev,
            QStringLiteral("page:machines")
        });
    };

    add(stopped, QStringLiteral("%1 stopped reporting"), QStringLiteral("%1 machines stopped reporting"),
        QStringLiteral("down"), Severity::Warning);
    add(back, QStringLiteral("%1 is back online"), QStringLiteral("%1 machines are back online"), QStringLiteral("up"),
        Severity::Info);
}

void FleetEvents::complianceEvents(const FleetSnapshot& a, const FleetSnapshot& b, QList<Notification>* out)
{
    QHash<QString, QStringList> byRule; // rule id -> machines newly failing it

    for (const QString& pair : b.failing)
    {
        if (a.failing.contains(pair))
        {
            continue;
        }

        const QString machine = pair.section(u'|', 0, 0);

        if (!a.presence.contains(machine))
        {
            continue; // a machine seen for the first time is not a change
        }

        byRule[pair.section(u'|', 1)] << machine;
    }

    QStringList rules = byRule.keys();

    rules.sort();

    for (const QString& rule : rules)
    {
        const QStringList ids = byRule.value(rule);
        const QString title = b.ruleTitles.value(rule, rule);
        QStringList sorted = ids;

        sorted.sort();
        out->append(
        {
            kCompliance, QStringLiteral("fail:%1:%2").arg(rule, sorted.join(u',')),
            ids.size() == 1 ? QStringLiteral("%1 fails “%2”").arg(namesOf(b, ids).first(), title)
                            : QStringLiteral("%1 machines fail “%2”").arg(ids.size()).arg(title),
            Notifier::nameList(namesOf(b, ids)), Severity::Warning, QStringLiteral("page:compliance")
        });
    }
}

void FleetEvents::rolloutEvents(const FleetSnapshot& a, const FleetSnapshot& b, QList<Notification>* out)
{
    QStringList ids = b.trippedCommands.keys();

    ids.sort();

    for (const QString& id : ids)
    {
        if (a.trippedCommands.contains(id))
        {
            continue;
        }

        out->append(
        {
            kRollouts, QStringLiteral("tripped:%1").arg(id),
            QStringLiteral("%1 is failing").arg(b.trippedCommands.value(id)),
            QStringLiteral("At least 20% of the machines that answered failed. Consider rolling back."),
            Severity::Critical, QStringLiteral("page:rollouts")
        });
    }
}

QList<notify::NotificationCategory> FleetEvents::categories()
{
    return
    {
        {
            kPresence, QStringLiteral("Machines going offline or coming back"),
            QStringLiteral("A machine stops reporting, or starts again."), true
        },
        {
            kCompliance, QStringLiteral("Compliance failures"),
            QStringLiteral("A machine starts failing a rule it passed before."), true
        },
        {
            kRollouts, QStringLiteral("Failing commands"),
            QStringLiteral("A command you sent fails on too many machines, or a staged rollout halts."), true
        },
        {
            kRings, QStringLiteral("Rings ready to approve"),
            QStringLiteral("The next ring of a staged rollout can be approved."), true
        },
        {
            kResults, QStringLiteral("Finished commands"),
            QStringLiteral("A command for several machines has finished on all of them, with the counts."), true
        },
        {
            kCertificates, QStringLiteral("Certificates that end"),
            QStringLiteral(
                "A certificate, or the policy approved with it, ends within a month, and again within a week."),
            true
        },
        {
            kConnection, QStringLiteral("Fleet server connection"),
            QStringLiteral("The server becomes unreachable, or comes back."), true
        }
    };
}

Notification FleetEvents::connectionLost(const QString& why)
{
    return
    {
        kConnection, QStringLiteral("lost"), QStringLiteral("Lost the fleet server"), why, Severity::Critical,
        QStringLiteral("page:settings")
    };
}

Notification FleetEvents::connectionRestored()
{
    return
    {
        kConnection,
        QStringLiteral("restored"),
        QStringLiteral("Fleet server reachable again"),
        {},
        Severity::Info,
        QStringLiteral("page:overview")
    };
}

} // namespace updraft::fleet_ui
