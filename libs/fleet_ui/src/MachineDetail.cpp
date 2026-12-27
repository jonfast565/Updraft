#include "updraft/fleet_ui/MachineDetail.h"

#include "updraft/fleet_ui/AsOf.h"
#include "updraft/fleet_ui/ChartItem.h"
#include "updraft/fleet_ui/MachineMetrics.h"
#include "updraft/fleet_ui/SecurityFacts.h"
#include "updraft/model/SystemReport.h"
#include "updraft/model/SystemWords.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/ui_style/ComputerWords.h"

#include <QLocale>

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

MachineDetail::MachineDetail(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_disks({ "name", "value", "tone" }),
      m_system({ "name", "value", "tone" }),
      m_computer({ "name", "value" }),
      m_security({ "name", "value" }),
      m_software({ "name", "version" }),
      m_findings({ "rule", "result", "tone", "evidence" }),
      m_installs(core->client()),
      m_changes(core->client()),
      m_accounts(core),
      m_vms(core)
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(kPassingMs);
    connect(&m_soon, &QTimer::timeout, this, &MachineDetail::ask);
    connect(core, &ConsoleCore::rulesChanged, this, &MachineDetail::judged);
}

void MachineDetail::show(const QJsonObject& listed)
{
    const bool another = listed.value(u"id") != m_listed.value(u"id");

    if (!another && listed == m_listed && known() && !m_failed)
    {
        return; // the server has nothing new: what it reports changes its last report too
    }

    m_listed = listed;

    if (another)
    {
        m_detail = {};
        m_failed = false;
        m_history.clear();

        if (m_tab == Vms)
        {
            m_tab = Summary; // few machines have any
        }
    }

    watch();
    put();

    if (machine().isEmpty())
    {
        return m_soon.stop();
    }

    if (!another)
    {
        return m_soon.isActive() ? void() : ask();
    }

    const bool rushing = m_came.isValid() && m_came.elapsed() < kPassingMs; // through the list with the arrow keys
    m_came.start();

    if (rushing)
    {
        return m_soon.start();
    }

    m_soon.stop();
    ask();
}

void MachineDetail::judged()
{
    if (m_core->rules() == m_rules)
    {
        return;
    }

    m_rules = m_core->rules();

    if (!known())
    {
        return;
    }

    put();
    ask();
}

QString MachineDetail::titleOf(const QString& rule) const
{
    for (const QJsonValue& r : m_rules)
    {
        if (r[u"id"].toString() == rule && !r[u"title"].toString().isEmpty())
        {
            return r[u"title"].toString();
        }
    }

    return rule;
}

void MachineDetail::ask()
{
    const QString id = machine();
    m_core->loadMachine(
        id,
        [this, self = QPointer(this), id](const QJsonObject& d)
        {
            if (self && id == machine())
            {
                took(d);
            }
        },
        [this, self = QPointer(this), id](const QString& metric, const QJsonArray& points)
        {
            if (!self || id != machine())
            {
                return;
            }

            m_history[metric] = ChartItem::pointsOf(points);
            emit changed();
        },
        [this, self = QPointer(this), id]
        {
            if (self && id == machine())
            {
                failed();
            }
        });
}

void MachineDetail::took(const QJsonObject& detail)
{
    if (detail.value(u"id").toString() != machine())
    {
        return;
    }

    m_detail = detail;
    m_asOf = QDateTime::currentDateTimeUtc();
    m_failed = false;
    put();
}

void MachineDetail::failed()
{
    m_failed = true;
    emit changed();
}

QString MachineDetail::stale() const
{
    return !m_failed ? QString() : known() ? AsOf::text(m_asOf) : tr("The details can't be loaded");
}

void MachineDetail::put()
{
    static const QHash<QString, Tone> tones
    {
        {
            "Compliant",
            Tone::Success
        },
        {
            "Non-compliant",
            Tone::Danger
        },
        {
            "Not applicable",
            Tone::Neutral
        },
        {
            "Excepted",
            Tone::Neutral
        }
    };

    QList<QVariantMap> security;
    QList<QVariantMap> software;
    QList<QVariantMap> findings;

    for (const auto& [name, value] : SecurityFacts::described(facts()))
    {
        security << QVariantMap
        {
            {
                "key",
                name
            },
            {
                "name",
                name
            },
            {
                "value",
                value
            }
        };
    }

    for (const QJsonValue& v : (known() ? m_detail : m_listed).value(u"products").toArray())
    {
        const QString product = v.toObject().value(u"product").toString();
        const QString version = v.toObject().value(u"installed").toString();
        software << QVariantMap
        {
            {
                "key",
                product
            },
            {
                "name",
                product
            },
            {
                "version",
                version.isEmpty() ? tr("Not installed") : version
            }
        };
    }

    for (const QJsonValue& v : m_detail.value(u"findings").toArray())
    {
        const QJsonObject object = v.toObject();
        const QString rule = object.value(u"rule").toString();
        const QString result = object.value(u"verdict").toString();
        findings << QVariantMap
        {
            {
                "key",
                rule
            },
            {
                "rule",
                titleOf(rule)
            },
            {
                "result",
                result
            },
            {
                "tone",
                int(tones.value(result, Tone::Warning))
            },
            {
                "evidence",
                object.value(u"evidence").toString()
            }
        };
    }

    const auto isBefore = [](const QVariantMap& a, const QVariantMap& b)
    {
        return a["tone"].toInt() > b["tone"].toInt();
    };

    std::ranges::stable_sort(findings,
                             isBefore); // what fails first
    putComputer();
    putDisks();
    putSystem();
    m_security.put(security);
    m_software.put(software);
    m_findings.put(findings);
    m_vms.show(machine(), facts());
    m_accounts.show(machine(), m_detail.value(u"accounts").toObject(), m_detail.value(u"admin_terms").toArray());

    if (m_tab == Vms && m_vms.total() == 0)
    {
        m_tab = Summary;
    }

    if (m_tab == Accounts && known() && !m_accounts.told())
    {
        m_tab = Summary;
    }

    emit changed();
}

// The last address is the server's own word: where the machine's last report came from.
void MachineDetail::putComputer()
{
    const QJsonObject computer = m_detail.value(u"computer").toObject();
    QList<QVariantMap> rows = ui_style::ComputerWords::rows(computer);

    if (const QString from = computer.value(u"seen_from").toString(); !from.isEmpty())
    {
        const QString when = MachinesModel::relativeTime(
            QDateTime::fromString(computer.value(u"seen_at").toString(), Qt::ISODate), QDateTime::currentDateTimeUtc());
        rows << QVariantMap
        {
            {
                "key",
                "seen_from"
            },
            {
                "name",
                tr("Last seen from")
            },
            {
                "value",
                tr("%1, %2").arg(from, when)
            }
        };
    }

    m_computer.put(rows);
}

void MachineDetail::putDisks()
{
    static const QHash<QString, QString> reasons
    {
        {
            "virtual",
            tr("Unknown: virtual disk")
        },
        {
            "no-tool",
            tr("Unknown: smartctl is not installed")
        },
        {
            "permission",
            tr("Unknown: no permission")
        },
        {
            "asleep",
            tr("Unknown: asleep")
        },
        {
            "unsupported",
            tr("Unknown: the disk doesn't say")
        },
        {
            "timeout",
            tr("Unknown: no answer in time")
        }
    };

    QList<QVariantMap> rows;

    for (const QJsonValue& v : m_detail.value(u"disks").toObject().value(u"disks").toArray())
    {
        const QString health = v[u"health"].toString();
        const QString name = v[u"name"].toString();
        const QString model = v[u"model"].toString();
        const QString said = health == u"good"      ? tr("Good")
                             : health == u"failing" ? tr("Failing")
                                                    : reasons.value(v[u"reason"].toString(), tr("Unknown"));
        const Tone tone = health == u"good" ? Tone::Success : health == u"failing" ? Tone::Danger : Tone::Neutral;
        rows << QVariantMap
        {
            {
                "key",
                name
            },
            {
                "name",
                model.isEmpty() ? name : model
            },
            {
                "value",
                tr("%1, %2 GB").arg(said, QLocale().toString(v[u"size_gb"].toDouble(), 'f', 0))
            },
            {
                "tone",
                int(tone)
            }
        };
    }

    m_disks.put(rows);
}

void MachineDetail::putSystem()
{
    using Is = SystemState::Is;
    QList<QVariantMap> rows;

    for (const auto& [id, s] : SystemReport::statesFrom(QtJson::fromQt(m_detail.value(u"system").toObject()))
                                   .value_or(SystemReport::States{}))
    {
        rows << QVariantMap
        {
            {
                "key",
                QString::fromStdString(id)
            },
            {
                "name",
                QString::fromStdString(SystemWords::name(id))
            },
            {
                "value",
                QString::fromStdString(SystemWords::line(s))
            },
            {
                "tone",
                int(SystemWords::wrong(s.is) ? Tone::Warning
                    : s.is == Is::InPlace    ? Tone::Success
                                             : Tone::Neutral)
            }
        };
    }

    m_system.put(rows);
}

QVariantList MachineDetail::volumes() const
{
    const auto gb = [](double n)
    {
        return QLocale().toString(n, 'f', n < 1 ? 2 : n < 100 ? 1 : 0);
    };

    QVariantList out;

    for (const QJsonValue& v : m_detail.value(u"disks").toObject().value(u"volumes").toArray())
    {
        const double total = v[u"total_gb"].toDouble();
        const double used = v[u"used_gb"].toDouble();

        if (total <= 0)
        {
            continue;
        }

        out << QVariantMap
        {
            {
                "name",
                v[u"shown"].toString()
            },
            {
                "now",
                tr("%1 of %2 GB free").arg(gb(total - used), gb(total))
            },
            {
                "share",
                std::clamp(used / total, 0.0, 1.0)
            }
        };
    }

    return out;
}

void MachineDetail::setTab(int tab)
{
    if (tab == m_tab)
    {
        return;
    }

    m_tab = tab;
    watch();
    emit changed();
}

// Asked for only while it is looked at.
void MachineDetail::watch()
{
    m_installs.watch(m_tab == Software ? machine() : QString());
    m_changes.watch(m_tab == History ? machine() : QString());
}

QStringList MachineDetail::tags() const
{
    return m_core->sorting()->labels(m_listed.value(u"tags").toVariant().toStringList());
}

QString MachineDetail::name() const
{
    return m_listed.isEmpty() ? QString() : MachinesModel::displayName(m_listed);
}

QString MachineDetail::about() const
{
    QStringList parts{ m_listed.value(u"platform").toString() };

    if (const QString agent = m_detail.value(u"agent").toString(); !agent.isEmpty())
    {
        parts << tr("agent %1").arg(agent);
    }

    parts += m_listed.value(u"host_groups").toVariant().toStringList();
    parts.removeAll(QString());
    return parts.join(QStringLiteral(", "));
}

QString MachineDetail::lastSeen() const
{
    return MachinesModel::relativeTime(QDateTime::fromString(m_listed.value(u"last_seen").toString(), Qt::ISODate),
                                       QDateTime::currentDateTimeUtc());
}

int MachineDetail::failing() const
{
    const auto& rows = m_findings.rows();
    const auto matches = [](const QVariantMap& r)
    {
        return r["tone"].toInt() == int(Tone::Danger);
    };

    return int(std::ranges::count_if(rows, matches));
}

// Only what the machine reports: a figure that is missing has no row.
QVariantList MachineDetail::load() const
{
    const QJsonObject object = facts();
    const auto gigabytes = [](double v)
    {
        return QLocale().toString(v, 'f', 1);
    };

    const double memory = object.value(u"memory.total_gb").toDouble();
    const double disk = object.value(u"disk.total_gb").toDouble();
    QVariantList out;

    if (object.value(u"cpu.percent").isDouble())
    {
        out << QVariantMap
        {
            {
                "name",
                tr("Processor")
            },
            {
                "now",
                QLocale().toString(object.value(u"cpu.percent").toDouble(), 'f', 1) + u'%'
            },
            {
                "points",
                m_history.value(MachineMetrics::kCpu)
            },
            {
                "unit",
                "%"
            },
            {
                "high",
                100
            },
            {
                "share",
                -1
            }
        };
    }

    if (memory > 0 && object.value(u"memory.used_gb").isDouble())
    {
        out << QVariantMap
        {
            {
                "name",
                tr("Memory")
            },
            {
                "now",
                tr("%1 of %2 GB").arg(gigabytes(object.value(u"memory.used_gb").toDouble()), gigabytes(memory))
            },
            {
                "points",
                m_history.value(MachineMetrics::kMemory)
            },
            {
                "unit",
                " GB"
            },
            {
                "high",
                memory
            },
            {
                "share",
                -1
            }
        };
    }

    if (disk > 0 && object.value(u"disk.used_gb").isDouble() && volumes().isEmpty())
    {
        // else it is among them
        const double used = object.value(u"disk.used_gb").toDouble();
        out << QVariantMap
        {
            {
                "name",
                tr("Disk")
            },
            {
                "now",
                tr("%1 of %2 GB free").arg(gigabytes(disk - used), gigabytes(disk))
            },
            {
                "points",
                QVariantList()
            },
            {
                "unit",
                " GB"
            },
            {
                "high",
                disk
            },
            {
                "share",
                std::clamp(used / disk, 0.0, 1.0)
            }
        };
    }

    return out;
}

} // namespace updraft::fleet_ui
