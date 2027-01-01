#include "updraft/fleet_ui/MachineDetail.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/MachineMetrics.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/ChartItem.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_ui/AsOf.h"
#include "updraft/fleet_ui/SecurityFacts.h"
#include "updraft/model/SystemReport.h"
#include "updraft/model/SystemWords.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/session_ui/MachineLimits.h"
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
    connect(core->session(), &SessionController::changed, this, &MachineDetail::changed); // what the role allows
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

void MachineDetail::showSoon(const QJsonObject& listed)
{
    m_came.start();
    show(listed);
}

QString MachineDetail::whyNot(fleet::CommandAction action) const
{
    const RoleGate* gate = m_core->session()->gate();

    return gate->may("operator") ? MachineLimits::why(m_listed, action) : gate->why("operator");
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

    const auto onMachine = [this, self = QPointer(this), id](const QJsonObject& d)
    {
        if (self && id == machine())
        {
            took(d);
        }
    };

    const auto onHistory = [this, self = QPointer(this), id](const QString& metric, const QJsonArray& points)
    {
        if (!self || id != machine())
        {
            return;
        }

        m_history[metric] = ChartItem::pointsOf(points);
        emit changed();
    };

    const auto onFailed = [this, self = QPointer(this), id]
    {
        if (self && id == machine())
        {
            failed();
        }
    };

    m_core->calls()->loadMachine(id, onMachine, onHistory, onFailed);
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
    putComputer();
    putDisks();
    putSystem();
    m_security.put(securityRows());
    m_software.put(softwareRows());
    m_findings.put(findingRows());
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

QList<QVariantMap> MachineDetail::securityRows() const
{
    QList<QVariantMap> rows;

    for (const auto& [name, value] : SecurityFacts::described(facts()))
    {
        rows << QVariantMap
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

    return rows;
}

QList<QVariantMap> MachineDetail::softwareRows() const
{
    QList<QVariantMap> rows;

    for (const QJsonValue& value : (known() ? m_detail : m_listed).value(u"products").toArray())
    {
        const QString product = value.toObject().value(u"product").toString();
        const QString version = value.toObject().value(u"installed").toString();
        rows << QVariantMap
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

    return rows;
}

QList<QVariantMap> MachineDetail::findingRows() const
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

    QList<QVariantMap> rows;

    for (const QJsonValue& value : m_detail.value(u"findings").toArray())
    {
        const QJsonObject finding = value.toObject();
        const QString rule = finding.value(u"rule").toString();
        const QString result = finding.value(u"verdict").toString();
        rows << QVariantMap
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
                finding.value(u"evidence").toString()
            }
        };
    }

    // what fails first
    const auto isBefore = [](const QVariantMap& a, const QVariantMap& b)
    {
        return a["tone"].toInt() > b["tone"].toInt();
    };

    std::ranges::stable_sort(rows, isBefore);
    return rows;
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
    const QJsonObject reported = facts();
    QVariantList out;

    if (reported.value(u"cpu.percent").isDouble())
    {
        out << processorLoad(reported.value(u"cpu.percent").toDouble());
    }

    const double memory = reported.value(u"memory.total_gb").toDouble();
    if (memory > 0 && reported.value(u"memory.used_gb").isDouble())
    {
        out << memoryLoad(reported.value(u"memory.used_gb").toDouble(), memory);
    }

    const double disk = reported.value(u"disk.total_gb").toDouble();
    if (disk > 0 && reported.value(u"disk.used_gb").isDouble() && volumes().isEmpty())
    {
        // else it is among them
        out << diskLoad(reported.value(u"disk.used_gb").toDouble(), disk);
    }

    return out;
}

QString MachineDetail::oneDecimal(double value)
{
    return QLocale().toString(value, 'f', 1);
}

QVariantMap MachineDetail::processorLoad(double percent) const
{
    return QVariantMap
    {
        { "name", tr("Processor") },
        { "now", oneDecimal(percent) + u'%' },
        { "points", m_history.value(MachineMetrics::kCpu) },
        { "unit", "%" },
        { "high", 100 },
        { "share", -1 }
    };
}

QVariantMap MachineDetail::memoryLoad(double used, double total) const
{
    return QVariantMap
    {
        { "name", tr("Memory") },
        { "now", tr("%1 of %2 GB").arg(oneDecimal(used), oneDecimal(total)) },
        { "points", m_history.value(MachineMetrics::kMemory) },
        { "unit", " GB" },
        { "high", total },
        { "share", -1 }
    };
}

QVariantMap MachineDetail::diskLoad(double used, double total)
{
    return QVariantMap
    {
        { "name", tr("Disk") },
        { "now", tr("%1 of %2 GB free").arg(oneDecimal(total - used), oneDecimal(total)) },
        { "points", QVariantList() },
        { "unit", " GB" },
        { "high", total },
        { "share", std::clamp(used / total, 0.0, 1.0) }
    };
}

} // namespace updraft::fleet_ui
