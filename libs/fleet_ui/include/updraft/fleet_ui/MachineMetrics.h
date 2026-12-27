// +--------------------------------------------------------------------------------------------------+
// | File:        MachineMetrics.h                                                                    |
// | Description: The figures of a machine the server keeps a history of (agents with                 |
// |              report.telemetry).                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QStringList>

namespace updraft::fleet_ui
{

// The figures of a machine the server keeps a history of (agents with report.telemetry).
class MachineMetrics
{
public:
    static constexpr const char* kCpu = "cpu.percent";
    static constexpr const char* kMemory = "memory.used_gb";

    static QStringList all() { return { kCpu, kMemory }; }
};

} // namespace updraft::fleet_ui
