#include "updraft/agent/ServiceUnit.h"

#include <QXmlStreamWriter>
#ifndef Q_OS_WIN
#include <unistd.h>
#endif

namespace updraft::agent {

QString launchdLabel(Scope scope) { return scope == Scope::System ? QStringLiteral("com.updraft.agent") : QStringLiteral("com.updraft.agent.user"); }

QString launchdPlist(const ServiceSpec &s)
{
    QString out;
    QXmlStreamWriter w(&out);   // escapes paths for us
    w.setAutoFormatting(true);
    w.writeStartDocument();
    out += QStringLiteral("<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n");
    w.writeStartElement("plist");
    w.writeAttribute("version", "1.0");
    w.writeStartElement("dict");
    auto kv = [&](const char *k, const QString &v) { w.writeTextElement("key", k); w.writeTextElement("string", v); };
    auto kb = [&](const char *k, bool v) { w.writeTextElement("key", k); w.writeEmptyElement(v ? "true" : "false"); };
    kv("Label", launchdLabel(s.scope));
    w.writeTextElement("key", "ProgramArguments");
    w.writeStartElement("array");
    for (const QString &a : {s.exePath, QStringLiteral("--foreground"), QStringLiteral("--config"), s.configPath}) w.writeTextElement("string", a);
    w.writeEndElement();
    kb("RunAtLoad", true);
    kb("KeepAlive", true);
    kb("AbandonProcessGroup", true);   // the self-update helper must survive the agent's exit
    w.writeTextElement("key", "Umask");   // 0022, as an integer: installed software stays readable
    w.writeTextElement("integer", "18");
    if (!s.logPath.isEmpty()) { kv("StandardOutPath", s.logPath); kv("StandardErrorPath", s.logPath); }
    w.writeEndElement();
    w.writeEndElement();
    w.writeEndDocument();
    return out;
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
