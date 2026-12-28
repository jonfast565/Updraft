#include "updraft/fleet_ui/SecurityFacts.h"

#include "Shown.h"

#include <QJsonValue>
#include <QLocale>
#include <QMap>

#include <algorithm>

namespace updraft::fleet_ui
{

namespace
{

const Shown kShown[] =
{
    {
        "security.disk_encryption",
        "Disk encryption",
        false
    },
    {
        "security.firewall",
        "Firewall",
        false
    },
    {
        "security.secure_boot",
        "Secure Boot",
        false
    },
    {
        "security.sip",
        "System Integrity (SIP)",
        true
    },
    {
        "security.gatekeeper",
        "Gatekeeper",
        true
    },
    {
        "os.updates_pending",
        "Updates",
        false
    },
    {
        "os.updates_waiting",
        "Waiting",
        false
    },
    {
        "os.updates_held",
        "Held back",
        false
    },
    {
        "os.reboot_pending",
        "Restart",
        false
    },
    {
        "os.last_boot",
        "Last started",
        false
    },
};

}

QString SecurityFacts::unknownText(const QString& reason)
{
    static const QMap<QString, QString> words =
    {
        // short: the panel is narrow
        {
            "permission",
            "no permission"
        },
        {
            "timeout",
            "timed out"
        },
        {
            "no-tool",
            "tool not installed"
        },
        {
            "failed",
            "check failed"
        },
        {
            "output",
            "unclear answer"
        },
        {
            "unsupported",
            "no way to ask here"
        },
        {
            "in-progress",
            "restart needed"
        },
        {
            "custom",
            "custom setup"
        },
        {
            "rules",
            "custom rules"
        },
        {
            "stale",
            "old update lists"
        },
    };

    const auto it = words.constFind(reason);

    return it == words.constEnd() ? QStringLiteral("Unknown") : QStringLiteral("Unknown (%1)").arg(*it);
}

QString SecurityFacts::ageText(double seconds)
{
    struct Step
    {
        double seconds;
        const char* one;
        const char* many;
    };

    static const Step steps[] =
    {
        {
            86400,
            "day",
            "days"
        },
        {
            3600,
            "hour",
            "hours"
        },
        {
            60,
            "minute",
            "minutes"
        }
    };

    for (const Step& s : steps)
    {
        const qint64 n = qint64(seconds / s.seconds);
        if (n >= 1)
        {
            return QStringLiteral("%1 %2 before report")
                .arg(QLocale().toString(n), QLatin1String(n == 1 ? s.one : s.many));
        }
    }

    return QStringLiteral("Just before report");
}

// "none", "all", "unknown" or KB numbers, as the agent words them.
QString SecurityFacts::namesText(const QString& names)
{
    static const QMap<QString, QString> words =
    {
        {
            "none",
            "None"
        },
        {
            "all",
            "All"
        },
        {
            "unknown",
            "Unknown"
        },
        {
            "",
            "Unknown"
        }
    };

    return words.value(names, names);
}

QString SecurityFacts::describe(const QString& fact, const QJsonObject& facts)
{
    static const QMap<QString, QString> words =
    {
        {
            "on",
            "On"
        },
        {
            "off",
            "Off"
        },
        {
            "yes",
            "Needed"
        },
        {
            "no",
            "Not needed"
        }
    };

    const QJsonValue value = facts.value(fact);

    if (value.isUndefined())
    {
        return QStringLiteral("Not reported");
    }

    if (value.isDouble() && value.toDouble() >= 0)
    {
        if (fact == u"os.last_boot")
        {
            return ageText(std::min(value.toDouble(), 1e12));
        }

        if (fact == u"os.updates_pending")
        {
            return value.toDouble() < 1
                       ? QStringLiteral("None waiting")
                       : QStringLiteral("%1 waiting").arg(QLocale().toString(value.toDouble(), 'f', 0));
        }
    }

    if (fact == u"os.updates_waiting" || fact == u"os.updates_held")
    {
        return namesText(value.toString());
    }

    const auto it = words.constFind(value.toString());

    return it == words.constEnd() ? unknownText(facts.value(fact + QStringLiteral(".reason")).toString()) : *it;
}

// Facts only a Mac has are left out for other systems: "Not reported" would read as something missing.
bool SecurityFacts::applies(const QString& fact, bool macOnly, const QJsonObject& facts)
{
    if (facts.contains(fact))
    {
        return true;
    }

    if (fact == u"os.updates_waiting" || fact == u"os.updates_held")
    {
        return false; // Windows only
    }

    const QString platform = facts.value(u"platform").toString();

    return !macOnly || platform.isEmpty() || platform.startsWith(u"macos");
}

QList<std::pair<QString, QString>> SecurityFacts::described(const QJsonObject& facts)
{
    QList<std::pair<QString, QString>> out;

    const auto matches = [&](const Shown& s)
    {
        return facts.contains(QLatin1String(s.fact));
    };

    if (std::none_of(std::begin(kShown), std::end(kShown), matches))
    {
        return out;
    }

    for (const Shown& s : kShown)
    {
        if (applies(QLatin1String(s.fact), s.macOnly, facts))
        {
            out.append({ QLatin1String(s.name), describe(QLatin1String(s.fact), facts) });
        }
    }

    return out;
}

} // namespace updraft::fleet_ui
