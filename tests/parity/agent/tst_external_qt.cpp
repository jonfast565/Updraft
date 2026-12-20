// Vendor installers: the runner (exit codes, timeout, cancel, no shell, hash re-check) and the agent's gates
// (off by default, product and host allow-lists, no credentials to the vendor, failure is reported as a failure).
#include "../../support/TestUtil.h"
#include "QtTestUtil.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/base/Text.h"
using updraft::agent::ExternalInstaller;

#include <QProcessEnvironment>
#include <algorithm>

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QThread>
#include <thread>

using updraft::base::Text;
using updraft::test::u8;

namespace {






} // namespace

class TstExternal : public QObject {
public:







    // The environment for each OS is exactly what the Qt runner built (its rules restated here over Qt's own view of
    // the environment), with variables of every kind set: kept, dropped, Windows-only and steering ones.
    void environmentMatchesTheQtRules()
    {
        const std::vector<std::pair<const char *, const char *>> vars = {{"SystemRoot", "C:\\Windows"}, {"windir", "W"}, {"ProgramData", "PD"},
            {"ProgramFiles(x86)", "PF86"}, {"TEMP", "T"}, {"LC_ALL", "de_DE.UTF-8"}, {"TMPDIR", "/tmp/x"}, {"LANG", ""}, {"LD_PRELOAD", "e"},
            {"DYLD_FOO", "e"}, {"http_proxy", "http://u:p@proxy"}};
        for (const auto &[k, v] : vars) qputenv(k, v);
        const QProcessEnvironment sys = QProcessEnvironment::systemEnvironment();
        for (const char *os : {"macos", "linux", "windows"}) {
            const bool win = QByteArray(os) == "windows";
            const QStringList keep = win ? QStringList{"SystemRoot", "windir", "ProgramData", "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432", "TEMP", "TMP", "ComSpec", "USERPROFILE", "APPDATA", "LOCALAPPDATA"}
                                         : QStringList{"HOME", "LANG", "LC_ALL", "TMPDIR", "USER", "LOGNAME"};
            QProcessEnvironment ref;
            for (const QString &k : keep) if (sys.contains(k)) ref.insert(k, sys.value(k));
            ref.insert("PATH", win ? sys.value("SystemRoot") + "\\System32;" + sys.value("SystemRoot") : QStringLiteral("/usr/bin:/bin:/usr/sbin:/sbin"));
            QStringList want = ref.toStringList();
            want.sort();
            QStringList got;
            for (const std::string &e : ExternalInstaller::cleanEnvironment(os).entries()) got << QString::fromStdString(e);
            got.sort();
            UPDRAFT_COMPARE(got, want);
        }
        for (const auto &[k, v] : vars) qunsetenv(k);
    }










};

UPDRAFT_CASE(TstExternal, environmentMatchesTheQtRules)
