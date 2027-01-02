#include "updraft/fleet_forms/VmFacts.h"

#include <QDateTime>
#include <QHash>
#include <QLocale>
#include <QStringList>

#include <algorithm>

namespace updraft::fleet_ui
{

QList<VmFacts::Snapshot> VmFacts::snapshotsOf(const QJsonObject& facts, const QString& vm)
{
    QList<Snapshot> out;

    const QString prefix = QStringLiteral("vmsnap.%1.").arg(vm);
    for (auto it = facts.constBegin(); !vm.isEmpty() && it != facts.constEnd(); ++it)
    {
        Snapshot snapshot;
        snapshot.name = it.key().mid(prefix.size());

        if (!it.key().startsWith(prefix) || !fleet::Vms::validSnapshotName(snapshot.name.toStdString()))
        {
            continue;
        }

        const QStringList parts = it.value().toString().split(u' ');
        if (parts.size() == 3)
        {
            readParts(parts, &snapshot);
        }

        out.push_back(snapshot);
    }

    const auto byTime = [](const Snapshot& a, const Snapshot& b)
    {
        return a.time > b.time;
    };

    std::ranges::stable_sort(out, byTime);
    return out;
}

// "<time> <bytes> <with|without>", each "?" when not known; anything else reads as not known.
void VmFacts::readParts(const QStringList& parts, Snapshot* snapshot)
{
    if (QDateTime::fromString(parts[0], Qt::ISODate).isValid())
    {
        snapshot->time = parts[0];
    }

    bool number = false;
    const qint64 bytes = parts[1].toLongLong(&number);
    if (number && bytes >= 0)
    {
        snapshot->bytes = bytes;
    }

    if (parts[2] == u"with" || parts[2] == u"without")
    {
        snapshot->memory = parts[2];
    }
}

QString VmFacts::snapshotDetails(const Snapshot& s)
{
    const QString time = s.time.isEmpty() ? QStringLiteral("time not known")
                                          : QLocale().toString(QDateTime::fromString(s.time, Qt::ISODate).toLocalTime(),
                                                               QLocale::ShortFormat);
    const QString size = s.bytes < 0 ? QStringLiteral("size not known")
                                     : QLocale().formattedDataSize(s.bytes, 1, QLocale::DataSizeTraditionalFormat);
    const QString memory = s.memory == u"with"      ? QStringLiteral("with memory")
                           : s.memory == u"without" ? QStringLiteral("disk only")
                                                    : QStringLiteral("memory not known");

    return QStringList{ time, size, memory }.join(QStringLiteral(" · "));
}

QString VmFacts::snapshotNote(const QString& state, int listed)
{
    static const QHash<QString, QString> why
    {
        {
            "unsupported",
            QStringLiteral("No snapshots: %1.")
                .arg(QString::fromStdString(fleet::Vms::snapshotReason("snapshots-unsupported")))
        },
        {
            "off",
            QStringLiteral("No snapshots: %1.").arg(QString::fromStdString(fleet::Vms::snapshotReason("snapshots-off")))
        }
    };

    if (why.contains(state))
    {
        return why.value(state);
    }

    bool number = false;
    const int total = state.toInt(&number);

    if (!number)
    {
        return QStringLiteral("Snapshots are unknown until the agent next does snapshot work.");
    }

    if (total == 0)
    {
        return QStringLiteral("No snapshots when the agent last looked.");
    }

    const QString more =
        total > listed ? QStringLiteral(" %1 more are not listed here (made by hand, or older).").arg(total - listed)
                       : QString();

    return QStringLiteral("%1 when the agent last looked.%2")
        .arg(total == 1 ? QStringLiteral("1 snapshot") : QStringLiteral("%1 snapshots").arg(total), more);
}

QList<VmFacts::Vm> VmFacts::vmsOf(const QJsonObject& facts)
{
    QList<Vm> vms;

    const QStringList permanent = words(facts, QStringLiteral("vms.permanent"));
    for (auto it = facts.constBegin(); it != facts.constEnd(); ++it)
    {
        if (it.key().startsWith(u"vm.") && it.value().isString())
        {
            const QString name = it.key().mid(3);

            vms.push_back({ name, it.value().toString(), permanent.contains(name) });
        }
    }

    return vms;
}

QStringList VmFacts::words(const QJsonObject& facts, const QString& key)
{
    return facts.value(key).toString().split(u' ', Qt::SkipEmptyParts);
}

QStringList VmFacts::othersIn(const QJsonObject& facts, const std::string& hypervisor)
{
    const QString key = QStringLiteral("vms.others.") + QString::fromStdString(hypervisor);
    const QString start = hypervisor.empty() ? key : key + QLatin1Char('.');
    QStringList out;

    for (auto it = facts.begin(); it != facts.end(); ++it)
    {
        if (it.key() == key || it.key().startsWith(start))
        {
            out += it.value().toString().split(QLatin1Char('/'), Qt::SkipEmptyParts);
        }
    }

    return out;
}

QString VmFacts::hypervisorOf(const QJsonObject& facts, const QString& vm)
{
    for (const std::string& h : fleet::Vms::hypervisors())
    {
        if (const QString name = QString::fromStdString(h); words(facts, QStringLiteral("vms.on.") + name).contains(vm))
        {
            return name;
        }
    }

    return {};
}

// What can follow the last thing the agent did; when that is not known, anything may (the hypervisor answers).
VmFacts::Allowed VmFacts::allowed(const QString& lastOp)
{
    static const QHash<QString, Allowed> after
    {
        {
            "created",
            { false, true, true, false }
        },
        {
            "started",
            { false, true, true, false }
        },
        {
            "resumed",
            { false, true, true, false }
        },
        {
            "stopped",
            { true, false, false, false }
        },
        {
            "suspended",
            { true, false, false, true }
        }, // "reverted": whatever it was then
    };

    return after.value(lastOp, Allowed
    {
        true,
        true,
        true,
        true
    });
}

VmFacts::Allowed VmFacts::allowed(const Vm& vm)
{
    Allowed can = allowed(vm.lastOp);
    can.keep = !vm.permanent;
    can.release = vm.permanent;

    return can;
}

QString VmFacts::lastOpText(const QString& lastOp)
{
    static const QHash<QString, QString> text
    {
        {
            "created",
            "Created and started"
        },
        {
            "started",
            "Started"
        },
        {
            "resumed",
            "Resumed"
        },
        {
            "stopped",
            "Stopped"
        },
        {
            "suspended",
            "Suspended"
        },
        {
            "reverted",
            "Reverted to a snapshot"
        },
        {
            "adopted",
            "Taken over"
        }
    };

    return text.value(lastOp, QStringLiteral("Not known"));
}

} // namespace updraft::fleet_ui
