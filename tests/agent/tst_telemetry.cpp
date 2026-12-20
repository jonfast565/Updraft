// Telemetry facts and fleet commands without Qt: the OS strings match what QSysInfo said (rules are written against
// them), and a verified command reaches only the agent's normal operations.
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/TelemetryCollector.h"
#include "updraft/base/OsVersion.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include <QStorageInfo>
#include <QSysInfo>
#include "Test.h"
#include <QtCore>

#include <map>

using namespace updraft;
using namespace updraft::agent;
using base::OsVersion;
using base::Text;

namespace {
class FakeTarget : public CommandTarget {
public:
    std::vector<std::string> calls;
    std::string deferral;
    bool ok = true;
    void checkNow() override { calls.push_back("check"); }
    void setPaused(bool p) override { calls.push_back(p ? "pause" : "resume"); }
    std::string deferralReason() const override { return deferral; }
    std::vector<std::string> productNames() const override { return {"app"}; }
    void acceptLicense(const std::string &p, const std::string &l) override { calls.push_back("licence " + p + " " + l); }
    bool install(const std::string &p, const std::string &v) override { calls.push_back("install " + p + " " + v); return ok; }
    bool rollback(const std::string &p, const std::string &v) override { calls.push_back("rollback " + p + " " + v); return ok; }
};
} // namespace

class TstTelemetry : public QObject {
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
        REQUIRE(std::abs(TelemetryCollector::freeGigabytes((QDir::tempPath() + "/not/yet/there").toStdString()) - qt) <= 0.2);
    }

    void macNamesFollowQtsTable()
    {
        UPDRAFT_COMPARE(OsVersion::macPrettyName(15, 2, 0), std::string("macOS Sequoia (15.2)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(26, 1, 3), std::string("macOS Tahoe (26.1.3)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(10, 15, 7), std::string("macOS Catalina (10.15.7)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(27, 2, 1), std::string("macOS 27.2.1"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(28, 0, 0), std::string("macOS 28.0"));
    }

    // Qt's /etc readers, quirks included: only double quotes are taken off, and a last line with no newline loses
    // its final character.
    void linuxReleaseFiles()
    {
        const auto with = [](std::map<std::string, std::string> files) {
            return [files](const std::string &p) { const auto it = files.find(p); return it == files.end() ? std::string() : it->second; };
        };
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/os-release", "ID=ubuntu\nPRETTY_NAME=\"Ubuntu 24.04.1 LTS\"\nVERSION_ID=\"24.04\"\n"}}), "Linux 6.8"), std::string("Ubuntu 24.04.1 LTS"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/usr/lib/os-release", "PRETTY_NAME='Arch Linux'\n"}}), "Linux 6.8"), std::string("'Arch Linux'"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/os-release", "PRETTY_NAME=\"Fedora 41\""}}), "Linux 6.8"), std::string("\"Fedora 41"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/os-release", "ID=x\n"}}), "Linux 6.8"), std::string("Linux 6.8"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/lsb-release", "DISTRIB_ID=Foo\nDISTRIB_RELEASE=2\nDISTRIB_DESCRIPTION=Foo\n"},
                                                  {"/etc/foo-release", "  Foo Linux 2 (Bar)\n"}}), "Linux 6.8"), std::string("Foo Linux 2 (Bar)"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/redhat-release", "Red Hat Enterprise Linux release 9.4 (Plow)\nmore\n"}}), "Linux 6.8"), std::string("Red Hat Enterprise Linux release 9.4 (Plow)"));
        UPDRAFT_COMPARE(OsVersion::linuxPrettyName(with({{"/etc/debian_version", "12.5\n"}}), "Linux 6.8"), std::string("Linux 6.8"));
    }

    void utf16Slices()
    {
        UPDRAFT_COMPARE(Text::leftUtf16("ab😀cd", 3), std::string("ab"));
        UPDRAFT_COMPARE(Text::leftUtf16("ab😀cd", 4), std::string("ab😀"));
        UPDRAFT_COMPARE(Text::rightUtf16("ab😀cd", 3), std::string("cd"));
        UPDRAFT_COMPARE(Text::rightUtf16("ab😀cd", 4), std::string("😀cd"));
        UPDRAFT_COMPARE(Text::leftUtf16("é", 10), std::string("é"));
    }

    void telemetryEntryShape()
    {
        AgentConfig c;
        c.platform = "macos-arm64";
        c.checkIntervalMinutes = 60;
        c.hostGroups = {"lab"};
        c.stateDir = QDir::tempPath().toStdString();
        TelemetryCollector::Inputs in{120, 3, "00ff", "1.2.0"};
        const base::Json o = TelemetryCollector::collect(c, in);
        UPDRAFT_COMPARE(o["type"].asString(), std::string("telemetry"));
        UPDRAFT_COMPARE(o["machine"].asString(), std::string("00ff"));
        UPDRAFT_COMPARE(o["host_groups"][std::size_t(0)].asString(), std::string("lab"));
        UPDRAFT_COMPARE(o["facts"]["agent.uptime_s"].asNumber(), 120.0);
        UPDRAFT_COMPARE(o["facts"]["os.version"].asString(), QSysInfo::prettyProductName().left(100).toStdString());
        REQUIRE((!o.contains("hostname") && !o.contains("label")));   // no names unless report.identify
        c.report.identify = true;
        c.report.label = "Desk";
        const base::Json id = TelemetryCollector::collect(c, in);
        UPDRAFT_COMPARE(id["label"].asString(), std::string("Desk"));
        UPDRAFT_COMPARE(id["hostname"].asString(), QSysInfo::machineHostName().left(100).toStdString());
    }

    void commandsUseTheTargetsOperations()
    {
        FakeTarget t;
        fleet::Command c;
        c.action = fleet::CommandAction::Install;
        c.product = "other";
        c.version = "2.0.0";
        UPDRAFT_COMPARE(CommandExecutor(t).run(c).code, std::string("no-product"));
        c.product = "app";
        t.deferral = "outside the maintenance window";
        UPDRAFT_COMPARE(CommandExecutor(t).run(c).code, std::string("held"));
        c.overrideWindow = true;
        c.acceptLicense = "EULA";
        UPDRAFT_COMPARE(CommandExecutor(t).run(c).outcome, std::string("applied"));
        t.ok = false;
        c.action = fleet::CommandAction::Rollback;
        const auto r = CommandExecutor(t).run(c);
        UPDRAFT_COMPARE(r.outcome + " " + r.code, std::string("failed rollback"));
        c.action = fleet::CommandAction::Pause;
        CommandExecutor(t).run(c);
        UPDRAFT_COMPARE(t.calls, (std::vector<std::string>{"licence app EULA", "install app 2.0.0", "rollback app 2.0.0", "pause"}));
    }
};

UPDRAFT_CASE(TstTelemetry, osStringsMatchQSysInfo)
UPDRAFT_CASE(TstTelemetry, macNamesFollowQtsTable)
UPDRAFT_CASE(TstTelemetry, linuxReleaseFiles)
UPDRAFT_CASE(TstTelemetry, utf16Slices)
UPDRAFT_CASE(TstTelemetry, telemetryEntryShape)
UPDRAFT_CASE(TstTelemetry, commandsUseTheTargetsOperations)
