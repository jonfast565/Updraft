#pragma once
#include "updraft/fleet_ui/DiskPie.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/fleet_ui/Sparkline.h"

#include <QFrame>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>

namespace updraft::fleet_ui {

// What one machine reports about its load (agents with report.telemetry): sparklines for processor and memory, and a pie
// for the disk its state lives on. Shows what was reported, never a verdict on it.
class UPDRAFT_FLEET_UI_EXPORT TelemetryPanel : public QFrame {
    Q_OBJECT
public:
    static constexpr const char *kCpuMetric = "cpu.percent";
    static constexpr const char *kMemoryMetric = "memory.used_gb";
    static QStringList historyMetrics() { return {kCpuMetric, kMemoryMetric}; }

    explicit TelemetryPanel(QWidget *parent = nullptr);
    void clear();
    void setFacts(const QJsonObject &facts);                          // the "facts" of GET /admin/machines/<id>
    void setHistory(const QString &metric, const QJsonArray &points);  // GET /admin/machines/<id>?history= "points"
    bool hasData() const { return m_hasFacts; }

    Sparkline *cpu() const { return m_cpu; }
    Sparkline *memory() const { return m_memory; }
    DiskPie *disk() const { return m_disk; }
    QLabel *cpuLabel() const { return m_cpuText; }
    QLabel *memoryLabel() const { return m_memoryText; }
    QLabel *diskLabel() const { return m_diskText; }
    QLabel *note() const { return m_note; }

private:
    void showRows(bool any);
    void describe();
    Sparkline *m_cpu, *m_memory;
    DiskPie *m_disk;
    QLabel *m_cpuText, *m_memoryText, *m_diskText, *m_note;
    QWidget *m_rows;
    bool m_hasFacts = false;
};

} // namespace updraft::fleet_ui
