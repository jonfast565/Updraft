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
} // namespace

class TstTelemetry : public QObject {
public:

    void macNamesFollowQtsTable()
    {
        UPDRAFT_COMPARE(OsVersion::macPrettyName(15, 2, 0), std::string("macOS Sequoia (15.2)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(26, 1, 3), std::string("macOS Tahoe (26.1.3)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(10, 15, 7), std::string("macOS Catalina (10.15.7)"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(27, 2, 1), std::string("macOS 27.2.1"));
        UPDRAFT_COMPARE(OsVersion::macPrettyName(28, 0, 0), std::string("macOS 28.0"));
    }




};

UPDRAFT_CASE(TstTelemetry, macNamesFollowQtsTable)
