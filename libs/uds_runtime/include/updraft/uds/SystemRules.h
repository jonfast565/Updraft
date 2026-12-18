#pragma once
#include "updraft/uds_runtime/Export.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

class QXmlStreamWriter;

// Pure command / file generators behind the FirewallAllow and ScheduledTask ops. Nothing here touches the system,
// so every platform's output can be checked as text on any host.
namespace updraft::uds::sysrules {

struct UPDRAFT_UDS_RUNTIME_EXPORT FirewallRule {
    QString name;
    QString program;         // executable the rule applies to (may be empty when a port is given)
    int port = 0;            // 0 = any port
    QString proto = QStringLiteral("tcp");
};

struct UPDRAFT_UDS_RUNTIME_EXPORT TaskDef {
    QString name;
    QString command;
    QString args;
    QString trigger = QStringLiteral("logon");   // logon | boot | daily
    QString at = QStringLiteral("03:00");        // HH:MM, daily only
    bool user = true;                            // per-user (no admin) instead of system-wide
};

// Command lines (program + arguments) that add / remove the rule; `os` is windows | macos | linux. `*note` explains
// what could not be expressed (e.g. program-only rules on Linux).
UPDRAFT_UDS_RUNTIME_EXPORT QList<QStringList> firewallAdd(const QString &os, const FirewallRule &r, QString *note);
UPDRAFT_UDS_RUNTIME_EXPORT QList<QStringList> firewallRemove(const QString &os, const FirewallRule &r);

UPDRAFT_UDS_RUNTIME_EXPORT QList<QStringList> windowsTaskCreate(const TaskDef &t);
UPDRAFT_UDS_RUNTIME_EXPORT QList<QStringList> windowsTaskDelete(const QString &name);
UPDRAFT_UDS_RUNTIME_EXPORT QByteArray launchdTaskPlist(const TaskDef &t);

// A launchd property list: Label and ProgramArguments, then whatever `rest` writes into the same dict.
class UPDRAFT_UDS_RUNTIME_EXPORT LaunchdPlist {
public:
    static QByteArray build(const QString &label, const QStringList &argv, const std::function<void(QXmlStreamWriter &)> &rest);
};
UPDRAFT_UDS_RUNTIME_EXPORT QByteArray systemdTaskService(const TaskDef &t);
UPDRAFT_UDS_RUNTIME_EXPORT QByteArray systemdTaskTimer(const TaskDef &t);

UPDRAFT_UDS_RUNTIME_EXPORT bool validTime(const QString &hhmm);

// Text written into unit files, .desktop entries and shell scripts may come from the user (custom page answers,
// --set). A control character (a line break would start a new key or command) is refused by the ops; everything else
// is quoted for the format it lands in.
UPDRAFT_UDS_RUNTIME_EXPORT bool hasControlChars(const QString &s);
UPDRAFT_UDS_RUNTIME_EXPORT QString systemdArg(const QString &arg);         // one ExecStart= word
UPDRAFT_UDS_RUNTIME_EXPORT QString systemdText(const QString &text);       // Description= (specifiers escaped)
UPDRAFT_UDS_RUNTIME_EXPORT QString desktopExecArg(const QString &arg);     // one Exec= word of a .desktop entry
UPDRAFT_UDS_RUNTIME_EXPORT QString shellArg(const QString &arg);           // one POSIX sh word

} // namespace updraft::uds::sysrules
