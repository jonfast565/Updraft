#include "updraft/agent/ServiceUnit.h"

#include "updraft/base/Plist.h"

#include <QStringList>
#ifndef Q_OS_WIN
#include <unistd.h>
#endif

namespace updraft::agent {

QString launchdLabel(Scope scope) { return scope == Scope::System ? QStringLiteral("com.updraft.agent") : QStringLiteral("com.updraft.agent.user"); }

QString launchdPlist(const ServiceSpec &s)
{
    using base::Plist;
    Plist::Dict d{{"Label", launchdLabel(s.scope).toStdString()},
                  {"ProgramArguments", Plist::strings({s.exePath.toStdString(), "--foreground", "--config", s.configPath.toStdString()})},
                  {"RunAtLoad", Plist::boolean(true)},
                  {"KeepAlive", Plist::boolean(true)},
                  {"AbandonProcessGroup", Plist::boolean(true)},   // the self-update helper must survive the agent's exit
                  {"Umask", Plist::integer(18)}};                  // 0022: installed software stays readable
    if (!s.logPath.isEmpty()) {
        d.emplace_back("StandardOutPath", s.logPath.toStdString());
        d.emplace_back("StandardErrorPath", s.logPath.toStdString());
    }
    return QString::fromStdString(Plist(std::move(d)).toXml(nullptr));
}

QString systemdUnit(const ServiceSpec &s)
{
    const auto q = [](const QString &a) { QString e = a; e.replace('\\', "\\\\").replace('"', "\\\""); return a.contains(' ') ? QStringLiteral("\"%1\"").arg(e) : e; };
    return QStringLiteral("[Unit]\nDescription=Updraft update agent\nAfter=network-online.target\nWants=network-online.target\n\n"
                          "[Service]\nType=simple\nExecStart=%1 --foreground --config %2\nRestart=on-failure\nRestartSec=10\n"
                          "# the self-update helper (updraft-swap) is started by the agent and must outlive it\nKillMode=process\n"
                          "# installed software must stay readable; the agent's state is private through its 0700 directory\nUMask=0022\n\n"
                          "[Install]\nWantedBy=%3\n")
        .arg(q(s.exePath), q(s.configPath), s.scope == Scope::System ? QStringLiteral("multi-user.target") : QStringLiteral("default.target"));
}

QString windowsServiceCommand(const ServiceSpec &s)
{
    return QStringLiteral("\"%1\" --service --config \"%2\"").arg(s.exePath, s.configPath);
}

QString serviceFilePath(Scope scope, const QString &home)
{
#if defined(Q_OS_MACOS)
    return scope == Scope::System ? QStringLiteral("/Library/LaunchDaemons/%1.plist").arg(launchdLabel(scope))
                                  : QStringLiteral("%1/Library/LaunchAgents/%2.plist").arg(home, launchdLabel(scope));
#else
    return scope == Scope::System ? QStringLiteral("/etc/systemd/system/updraftd.service") : QStringLiteral("%1/.config/systemd/user/updraftd.service").arg(home);
#endif
}

QStringList defaultRestartCommand(Scope scope)
{
#if defined(Q_OS_WIN)
    Q_UNUSED(scope);
    return {QStringLiteral("sc.exe"), QStringLiteral("start"), QStringLiteral("UpdraftAgent")};
#elif defined(Q_OS_MACOS)
    const QString domain = scope == Scope::System ? QStringLiteral("system") : QStringLiteral("gui/%1").arg(::getuid());
    return {QStringLiteral("/bin/launchctl"), QStringLiteral("kickstart"), QStringLiteral("-k"), domain + u'/' + launchdLabel(scope)};
#else
    if (scope == Scope::System) return {QStringLiteral("systemctl"), QStringLiteral("restart"), QStringLiteral("updraftd.service")};
    return {QStringLiteral("systemctl"), QStringLiteral("--user"), QStringLiteral("restart"), QStringLiteral("updraftd.service")};
#endif
}

QStringList defaultStopCommand(Scope scope)
{
    Q_UNUSED(scope);
#if defined(Q_OS_WIN)
    return {QStringLiteral("sc.exe"), QStringLiteral("stop"), QStringLiteral("UpdraftAgent")};
#else
    return {};
#endif
}

} // namespace updraft::agent
