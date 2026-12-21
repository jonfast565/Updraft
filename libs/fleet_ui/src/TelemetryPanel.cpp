#include "updraft/fleet_ui/TelemetryPanel.h"

#include <QGridLayout>
#include <QLocale>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

namespace {
QString gigabytes(double v) { return QLocale().toString(v, 'f', 1) + QStringLiteral(" GB"); }
QLabel *mutedLabel(const QString &name)
{
    auto *l = new QLabel;
    l->setProperty("muted", true);
    l->setAccessibleName(name);
    l->setWordWrap(true);
    return l;
}
} // namespace

TelemetryPanel::TelemetryPanel(QWidget *parent)
    : QFrame(parent), m_cpu(new Sparkline(QStringLiteral("CPU history"), QStringLiteral("%"))),
      m_memory(new Sparkline(QStringLiteral("Memory history"), QStringLiteral(" GB"))), m_disk(new DiskPie),
      m_cpuText(mutedLabel(QStringLiteral("CPU now"))), m_memoryText(mutedLabel(QStringLiteral("Memory now"))),
      m_diskText(mutedLabel(QStringLiteral("Disk now"))), m_note(mutedLabel(QStringLiteral("Telemetry status"))), m_rows(new QWidget)
{
    setObjectName(QStringLiteral("telemetryPanel"));
    m_cpu->setRange(0, 100);
    auto *grid = new QGridLayout(m_rows);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setColumnStretch(1, 1);
    grid->addWidget(m_cpuText, 0, 0);
    grid->addWidget(m_cpu, 0, 1);
    grid->addWidget(m_memoryText, 1, 0);
    grid->addWidget(m_memory, 1, 1);
    grid->addWidget(m_diskText, 2, 0);
    grid->addWidget(m_disk, 2, 1, Qt::AlignLeft);
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(m_rows);
    l->addWidget(m_note);
    setAccessibleName(QStringLiteral("Machine load"));
    clear();
}

void TelemetryPanel::showRows(bool any)
{
    m_rows->setVisible(any);
    m_note->setVisible(!any);
}

void TelemetryPanel::clear()
{
    m_hasFacts = false;
    m_cpu->setSamples({});
    m_memory->setSamples({});
    m_disk->clear();
    for (QLabel *t : {m_cpuText, m_memoryText, m_diskText}) t->clear();
    m_note->setText(QStringLiteral("No load figures yet. An agent sends them when its report.telemetry setting is on."));
    showRows(false);
    setAccessibleDescription(m_note->text());
}

void TelemetryPanel::setFacts(const QJsonObject &facts)
{
    const auto num = [&](const char *key, double *out) {
        const QJsonValue v = facts.value(QLatin1String(key));
        if (v.isDouble()) *out = v.toDouble();
        return v.isDouble();
    };
    double cpu = 0, memUsed = 0, memTotal = 0, diskUsed = 0, diskTotal = 0;
    const bool haveCpu = num("cpu.percent", &cpu), haveMem = num("memory.used_gb", &memUsed) && num("memory.total_gb", &memTotal) && memTotal > 0,
               haveDisk = num("disk.used_gb", &diskUsed) && num("disk.total_gb", &diskTotal) && diskTotal > 0;
    m_hasFacts = haveCpu || haveMem || haveDisk;
    if (!m_hasFacts) { clear(); return; }
    m_cpuText->setText(haveCpu ? QStringLiteral("CPU\n%1%").arg(QLocale().toString(cpu, 'f', 1)) : QStringLiteral("CPU\nnot reported"));
    m_memoryText->setText(haveMem ? QStringLiteral("Memory\n%1 of %2").arg(gigabytes(memUsed), gigabytes(memTotal)) : QStringLiteral("Memory\nnot reported"));
    m_memory->setRange(0, haveMem ? memTotal : 0);
    haveDisk ? m_disk->setUsage(diskUsed, diskTotal) : m_disk->clear();
    m_diskText->setText(haveDisk ? QStringLiteral("Disk\n%1 used\n%2 free\nof %3").arg(gigabytes(diskUsed), gigabytes(diskTotal - diskUsed), gigabytes(diskTotal))
                                 : QStringLiteral("Disk\nnot reported"));
    showRows(true);
    describe();
}

void TelemetryPanel::describe()
{
    setAccessibleDescription(QStringLiteral("%1. %2. %3.").arg(m_cpu->summary(), m_memory->summary(), m_disk->summary()));
}

void TelemetryPanel::setHistory(const QString &metric, const QJsonArray &points)
{
    Sparkline *chart = metric == QLatin1String(kCpuMetric) ? m_cpu : metric == QLatin1String(kMemoryMetric) ? m_memory : nullptr;
    if (!chart) return;
    chart->setSamplesFromJson(points);
    describe();
}

} // namespace updraft::fleet_ui
