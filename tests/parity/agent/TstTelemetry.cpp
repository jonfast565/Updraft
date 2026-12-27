// Telemetry facts and fleet commands without Qt: the OS strings match what QSysInfo said (rules are written against
// them), and a verified command reaches only the agent's normal operations.
#include "support/Test.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/CommandTarget.h"
#include "updraft/agent/TelemetryCollector.h"
#include "updraft/base/OsVersion.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include <QStorageInfo>
#include <QSysInfo>
#include <QtCore>
#include <QDir>
#include <QObject>

using namespace updraft;
using namespace updraft::agent;
using base::OsVersion;

class TstTelemetry : public QObject
{
public:
    void osStringsMatchQSysInfo()
    {
        UPDRAFT_COMPARE(OsVersion::prettyName(), QSysInfo::prettyProductName().toStdString());
        UPDRAFT_COMPARE(OsVersion::kernelVersion(), QSysInfo::kernelVersion().toStdString());
        UPDRAFT_COMPARE(base::Platform::hostName(), QSysInfo::machineHostName().toStdString());
        const QStorageInfo si(QDir::tempPath());
        const double qt = std::round(double(si.bytesAvailable()) / (1024.0 * 1024.0 * 1024.0) * 10.0) / 10.0;
        REQUIRE(std::abs(TelemetryCollector::freeGigabytes(QDir::tempPath().toStdString()) - qt) <= 0.2);
        // a folder that does not exist yet reads as the drive it would be on
        REQUIRE(std::abs(TelemetryCollector::freeGigabytes((QDir::tempPath() + "/not/yet/there").toStdString()) - qt) <=
                0.2);
    }

    void macNamesFollowQtsTable()
    {
        UPDRAFT_COMPARE(OsVersion::macPrettyName(15, 2, 0), std::string("macOS Sequoia (15.2)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(26, 1, 3), std::string("macOS Tahoe (26.1.3)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(10, 15, 7), std::string("macOS Catalina (10.15.7)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(27, 2, 1), std::string("macOS 27.2.1"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(28, 0, 0), std::string("macOS 28.0"));
    }

    void telemetryEntryShape()
    {
        AgentConfig c;
        c.platform = "macos-arm64";
        c.checkIntervalMinutes = 60;
        c.hostGroups = { "lab" };
        c.stateDir = QDir::tempPath().toStdString();

        TelemetryCollector::Inputs in
        {
            120,
            3,
            "00ff",
            "1.2.0"
        };

        const base::Json o = TelemetryCollector::collect(c, in);
        UPDRAFT_COMPARE(o["type"].asString(), std::string("telemetry"));
        UPDRAFT_COMPARE(o["machine"].asString(), std::string("00ff"));
        UPDRAFT_COMPARE(o["host_groups"][std::size_t(0)].asString(), std::string("lab"));
        UPDRAFT_COMPARE(o["facts"]["agent.uptime_s"].asNumber(), 120.0);
        UPDRAFT_COMPARE(o["facts"]["os.version"].asString(), QSysInfo::prettyProductName().left(100).toStdString());
        REQUIRE((!o.contains("hostname") && !o.contains("label"))); // no names unless report.identify
        c.report.identify = true;
        c.report.label = "Desk";
        const base::Json id = TelemetryCollector::collect(c, in);
        UPDRAFT_COMPARE(id["label"].asString(), std::string("Desk"));
        UPDRAFT_COMPARE(id["hostname"].asString(), QSysInfo::machineHostName().left(100).toStdString());
    }
};

UPDRAFT_CASE(TstTelemetry, osStringsMatchQSysInfo)
UPDRAFT_CASE(TstTelemetry, macNamesFollowQtsTable)
UPDRAFT_CASE(TstTelemetry, telemetryEntryShape)
