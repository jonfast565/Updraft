#include "updraft/uds/SystemRules.h"
#include "updraft/base/Xml.h"

#include <QDir>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include "Test.h"
#include <QtCore>

// The Qt generators SystemRules replaced, kept to compare against on random input.
namespace reference {

struct FirewallRule {
    QString name;
    QString program;         // executable the rule applies to (may be empty when a port is given)
    int port = 0;            // 0 = any port
    QString proto = QStringLiteral("tcp");
};

struct TaskDef {
    QString name;
    QString command;
    QString args;
    QString trigger = QStringLiteral("logon");   // logon | boot | daily
    QString at = QStringLiteral("03:00");        // HH:MM, daily only
    bool user = true;                            // per-user (no admin) instead of system-wide
};

// Command lines (program + arguments) that add / remove the rule; `os` is windows | macos | linux. `*note` explains
// what could not be expressed (e.g. program-only rules on Linux).
QList<QStringList> firewallAdd(const QString &os, const FirewallRule &r, QString *note);
QList<QStringList> firewallRemove(const QString &os, const FirewallRule &r);

QList<QStringList> windowsTaskCreate(const TaskDef &t);
QList<QStringList> windowsTaskDelete(const QString &name);
QByteArray launchdTaskPlist(const TaskDef &t);

QByteArray systemdTaskService(const TaskDef &t);
QByteArray systemdTaskTimer(const TaskDef &t);

bool validTime(const QString &hhmm);

// Text written into unit files, .desktop entries and shell scripts may come from the user (custom page answers,
// --set). A control character (a line break would start a new key or command) is refused by the ops; everything else
// is quoted for the format it lands in.
bool hasControlChars(const QString &s);
QString systemdArg(const QString &arg);         // one ExecStart= word
QString systemdText(const QString &text);       // Description= (specifiers escaped)
QString desktopExecArg(const QString &arg);     // one Exec= word of a .desktop entry
QString shellArg(const QString &arg);           // one POSIX sh word

} // namespace updraft::uds::sysrules
namespace reference {







namespace {


} // namespace









} // namespace updraft::uds::sysrules

using updraft::uds::FirewallRule;
using updraft::uds::SystemRules;
using updraft::uds::TaskDef;

namespace {

} // namespace

class TstUdsSysRules : public QObject {
public:
};

