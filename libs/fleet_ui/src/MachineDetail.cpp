#include "updraft/fleet_ui/MachineDetail.h"
#include "updraft/fleet_ui/ChartItem.h"
#include "updraft/fleet_ui/SecurityPanel.h"
#include "updraft/fleet_ui/TelemetryPanel.h"

#include <QLocale>

namespace updraft::fleet_ui {

using ui_style::Tone;

MachineDetail::MachineDetail(ConsoleCore *core, QObject *parent)
    : QObject(parent), m_core(core), m_security({"name", "value"}), m_software({"name", "version"}), m_findings({"rule", "result", "tone", "evidence"}), m_installs(core->client()), m_vms(core) {}

void MachineDetail::show(const QJsonObject &listed)
{
    const bool another = listed.value(u"id") != m_listed.value(u"id");
    m_listed = listed;
    if (another) {
        m_detail = {};
        m_history.clear();
        if (m_tab == Vms) m_tab = Summary;   // few machines have any
    }
    watch();
    put();
    if (!machine().isEmpty()) ask();
}

void MachineDetail::ask()
{
    const QString id = machine();
    m_core->loadMachine(id, [this, self = QPointer(this), id](const QJsonObject &d) { if (self && id == machine()) took(d); },
                        [this, self = QPointer(this), id](const QString &metric, const QJsonArray &points) {
                            if (!self || id != machine()) return;
                            m_history[metric] = ChartItem::pointsOf(points);
                            emit changed();
                        });
}

void MachineDetail::took(const QJsonObject &detail)
{
    if (detail.value(u"id").toString() != machine()) return;
    m_detail = detail;
    put();
}

void MachineDetail::put()
{
    static const QHash<QString, Tone> tones{{"Compliant", Tone::Success}, {"Non-compliant", Tone::Danger}, {"Not applicable", Tone::Neutral}, {"Excepted", Tone::Neutral}};
    QList<QVariantMap> security, software, findings;
    for (const auto &[name, value] : SecurityPanel::described(facts())) security << QVariantMap{{"key", name}, {"name", name}, {"value", value}};
    for (const QJsonValue &v : (known() ? m_detail : m_listed).value(u"products").toArray()) {
        const QString product = v.toObject().value(u"product").toString(), version = v.toObject().value(u"installed").toString();
        software << QVariantMap{{"key", product}, {"name", product}, {"version", version.isEmpty() ? tr("Not installed") : version}};
    }
    for (const QJsonValue &v : m_detail.value(u"findings").toArray()) {
        const QJsonObject f = v.toObject();
        const QString rule = f.value(u"rule").toString(), result = f.value(u"verdict").toString();
        findings << QVariantMap{{"key", rule}, {"rule", rule}, {"result", result}, {"tone", int(tones.value(result, Tone::Warning))}, {"evidence", f.value(u"evidence").toString()}};
    }
    std::stable_sort(findings.begin(), findings.end(), [](const QVariantMap &a, const QVariantMap &b) { return a["tone"].toInt() > b["tone"].toInt(); });   // what fails first
    m_security.put(security);
    m_software.put(software);
    m_findings.put(findings);
    m_vms.show(machine(), facts());
    if (m_tab == Vms && m_vms.total() == 0) m_tab = Summary;
    emit changed();
}

void MachineDetail::setTab(int tab)
{
    if (tab == m_tab) return;
    m_tab = tab;
    watch();
    emit changed();
}

void MachineDetail::watch() { m_installs.watch(m_tab == Software ? machine() : QString()); }   // asked for only while it is looked at

QStringList MachineDetail::tags() const { return m_core->sorting()->labels(m_listed.value(u"tags").toVariant().toStringList()); }

QString MachineDetail::name() const { return m_listed.isEmpty() ? QString() : MachinesModel::displayName(m_listed); }

QString MachineDetail::about() const
{
    QStringList parts{m_listed.value(u"platform").toString()};
    if (const QString agent = m_detail.value(u"agent").toString(); !agent.isEmpty()) parts << tr("agent %1").arg(agent);
    parts += m_listed.value(u"host_groups").toVariant().toStringList();
    parts.removeAll(QString());
    return parts.join(QStringLiteral(", "));
}

QString MachineDetail::lastSeen() const
{
    return MachinesModel::relativeTime(QDateTime::fromString(m_listed.value(u"last_seen").toString(), Qt::ISODate), QDateTime::currentDateTimeUtc());
}

int MachineDetail::failing() const
{
    const auto &rows = m_findings.rows();
    return int(std::count_if(rows.begin(), rows.end(), [](const QVariantMap &r) { return r["tone"].toInt() == int(Tone::Danger); }));
}

// Only what the machine reports: a figure that is missing has no row.
QVariantList MachineDetail::load() const
{
    const QJsonObject f = facts();
    const auto gigabytes = [](double v) { return QLocale().toString(v, 'f', 1); };
    const double memory = f.value(u"memory.total_gb").toDouble(), disk = f.value(u"disk.total_gb").toDouble();
    QVariantList out;
    if (f.value(u"cpu.percent").isDouble())
        out << QVariantMap{{"name", tr("Processor")}, {"now", QLocale().toString(f.value(u"cpu.percent").toDouble(), 'f', 1) + u'%'}, {"points", m_history.value(TelemetryPanel::kCpuMetric)}, {"unit", "%"}, {"high", 100}, {"share", -1}};
    if (memory > 0 && f.value(u"memory.used_gb").isDouble())
        out << QVariantMap{{"name", tr("Memory")}, {"now", tr("%1 of %2 GB").arg(gigabytes(f.value(u"memory.used_gb").toDouble()), gigabytes(memory))}, {"points", m_history.value(TelemetryPanel::kMemoryMetric)}, {"unit", " GB"}, {"high", memory}, {"share", -1}};
    if (disk > 0 && f.value(u"disk.used_gb").isDouble()) {
        const double used = f.value(u"disk.used_gb").toDouble();
        out << QVariantMap{{"name", tr("Disk")}, {"now", tr("%1 of %2 GB free").arg(gigabytes(disk - used), gigabytes(disk))}, {"points", QVariantList()}, {"unit", " GB"}, {"high", disk}, {"share", std::clamp(used / disk, 0.0, 1.0)}};
    }
    return out;
}

} // namespace updraft::fleet_ui
