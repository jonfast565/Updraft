#include "updraft/uds/SystemRules.h"

#include <QDir>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QXmlStreamWriter>

namespace updraft::uds::sysrules {

bool validTime(const QString &t)
{
    static const QRegularExpression re(QRegularExpression::anchoredPattern(QStringLiteral("([01]\\d|2[0-3]):[0-5]\\d")));
    return re.match(t).hasMatch();
}

bool hasControlChars(const QString &s)
{
    for (const QChar c : s)
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) return true;
    return false;
}

QString systemdArg(const QString &arg)
{
    QString r = arg;
    r.replace(u'\\', QStringLiteral("\\\\")).replace(u'"', QStringLiteral("\\\"")).replace(u'%', QStringLiteral("%%")).replace(u'$', QStringLiteral("$$"));
    return u'"' + r + u'"';
}

QString systemdText(const QString &text) { return QString(text).replace(u'%', QStringLiteral("%%")); }

QString desktopExecArg(const QString &arg)
{
    // Desktop Entry spec: inside double quotes, escape " ` $ and \ with a backslash; then the key's own \ escaping doubles every backslash
    QString r;
    for (const QChar c : arg) {
        if (c == u'"' || c == u'`' || c == u'$' || c == u'\\') r += u'\\';
        r += c;
    }
    r.replace(u'\\', QStringLiteral("\\\\"));
    r.replace(u'%', QStringLiteral("%%"));
    return u'"' + r + u'"';
}

QString shellArg(const QString &arg) { return u'\'' + QString(arg).replace(u'\'', QStringLiteral("'\\''")) + u'\''; }

namespace {
QString nativePath(const QString &p) { return QDir::toNativeSeparators(p); }

QString quoteWin(const QString &s) { return QStringLiteral("\"%1\"").arg(s); }

QStringList argvOf(const TaskDef &t)
{
    QStringList v{t.command};
    if (!t.args.trimmed().isEmpty()) v += QProcess::splitCommand(t.args);
    return v;
}
} // namespace

QList<QStringList> firewallAdd(const QString &os, const FirewallRule &r, QString *note)
{
    if (os == u"windows") {
        QStringList a{QStringLiteral("netsh"), QStringLiteral("advfirewall"), QStringLiteral("firewall"), QStringLiteral("add"), QStringLiteral("rule"),
                      QStringLiteral("name=") + r.name, QStringLiteral("dir=in"), QStringLiteral("action=allow"), QStringLiteral("enable=yes")};
        if (!r.program.isEmpty()) a << QStringLiteral("program=") + nativePath(r.program);
        if (r.port > 0) a << QStringLiteral("protocol=") + r.proto.toUpper() << QStringLiteral("localport=%1").arg(r.port);
        return {a};
    }
    if (os == u"macos") {
        if (r.port > 0 && note) *note = QStringLiteral("the macOS application firewall filters by program, not port; the port was ignored");
        if (r.program.isEmpty()) { if (note) *note = QStringLiteral("macOS firewall rules need a program"); return {}; }
        const QString tool = QStringLiteral("/usr/libexec/ApplicationFirewall/socketfilterfw");
        return {{tool, QStringLiteral("--add"), r.program}, {tool, QStringLiteral("--unblockapp"), r.program}};
    }
    // linux: ufw or firewalld, whichever is installed
    if (r.port <= 0) { if (note) *note = QStringLiteral("Linux firewalls filter by port; give /port (program-only rule skipped)"); return {}; }
    const QString spec = QStringLiteral("%1/%2").arg(r.port).arg(r.proto);
    if (!QStandardPaths::findExecutable(QStringLiteral("ufw")).isEmpty()) return {{QStringLiteral("ufw"), QStringLiteral("allow"), spec}};
    if (!QStandardPaths::findExecutable(QStringLiteral("firewall-cmd")).isEmpty())
        return {{QStringLiteral("firewall-cmd"), QStringLiteral("--permanent"), QStringLiteral("--add-port=") + spec}, {QStringLiteral("firewall-cmd"), QStringLiteral("--reload")}};
    if (note) *note = QStringLiteral("no supported firewall (ufw, firewalld) found; nothing changed");
    return {};
}

QList<QStringList> firewallRemove(const QString &os, const FirewallRule &r)
{
    if (os == u"windows")
        return {{QStringLiteral("netsh"), QStringLiteral("advfirewall"), QStringLiteral("firewall"), QStringLiteral("delete"), QStringLiteral("rule"), QStringLiteral("name=") + r.name}};
    if (os == u"macos") {
        if (r.program.isEmpty()) return {};
        return {{QStringLiteral("/usr/libexec/ApplicationFirewall/socketfilterfw"), QStringLiteral("--remove"), r.program}};
    }
    if (r.port <= 0) return {};
    const QString spec = QStringLiteral("%1/%2").arg(r.port).arg(r.proto);
    if (!QStandardPaths::findExecutable(QStringLiteral("ufw")).isEmpty()) return {{QStringLiteral("ufw"), QStringLiteral("delete"), QStringLiteral("allow"), spec}};
    if (!QStandardPaths::findExecutable(QStringLiteral("firewall-cmd")).isEmpty())
        return {{QStringLiteral("firewall-cmd"), QStringLiteral("--permanent"), QStringLiteral("--remove-port=") + spec}, {QStringLiteral("firewall-cmd"), QStringLiteral("--reload")}};
    return {};
}

QList<QStringList> windowsTaskCreate(const TaskDef &t)
{
    QString tr = quoteWin(nativePath(t.command));
    if (!t.args.trimmed().isEmpty()) tr += u' ' + t.args;
    QStringList a{QStringLiteral("schtasks"), QStringLiteral("/Create"), QStringLiteral("/TN"), t.name, QStringLiteral("/TR"), tr, QStringLiteral("/F")};
    if (t.trigger == u"boot") a << QStringLiteral("/SC") << QStringLiteral("ONSTART");
    else if (t.trigger == u"daily") a << QStringLiteral("/SC") << QStringLiteral("DAILY") << QStringLiteral("/ST") << t.at;
    else a << QStringLiteral("/SC") << QStringLiteral("ONLOGON");
    if (!t.user) a << QStringLiteral("/RU") << QStringLiteral("SYSTEM");
    return {a};
}

QList<QStringList> windowsTaskDelete(const QString &name)
{
    return {{QStringLiteral("schtasks"), QStringLiteral("/Delete"), QStringLiteral("/TN"), name, QStringLiteral("/F")}};
}

QByteArray LaunchdPlist::build(const QString &label, const QStringList &argv, const std::function<void(QXmlStreamWriter &)> &rest)
{
    QByteArray out;
    QXmlStreamWriter w(&out);
    w.setAutoFormatting(true);
    w.writeStartDocument();
    w.writeDTD(QStringLiteral("<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">"));
    w.writeStartElement(QStringLiteral("plist"));
    w.writeAttribute(QStringLiteral("version"), QStringLiteral("1.0"));
    w.writeStartElement(QStringLiteral("dict"));
    w.writeTextElement(QStringLiteral("key"), QStringLiteral("Label"));
    w.writeTextElement(QStringLiteral("string"), label);
    w.writeTextElement(QStringLiteral("key"), QStringLiteral("ProgramArguments"));
    w.writeStartElement(QStringLiteral("array"));
    for (const QString &s : argv) w.writeTextElement(QStringLiteral("string"), s);
    w.writeEndElement();
    rest(w);
    w.writeEndElement();
    w.writeEndElement();
    w.writeEndDocument();
    return out;
}

QByteArray launchdTaskPlist(const TaskDef &t)
{
    return LaunchdPlist::build(t.name, argvOf(t), [&t](QXmlStreamWriter &w) {
        if (t.trigger == u"daily") {
            w.writeTextElement(QStringLiteral("key"), QStringLiteral("StartCalendarInterval"));
            w.writeStartElement(QStringLiteral("dict"));
            w.writeTextElement(QStringLiteral("key"), QStringLiteral("Hour"));
            w.writeTextElement(QStringLiteral("integer"), QString::number(t.at.section(u':', 0, 0).toInt()));
            w.writeTextElement(QStringLiteral("key"), QStringLiteral("Minute"));
            w.writeTextElement(QStringLiteral("integer"), QString::number(t.at.section(u':', 1, 1).toInt()));
            w.writeEndElement();
            return;
        }
        w.writeTextElement(QStringLiteral("key"), QStringLiteral("RunAtLoad"));   // logon (agents) / boot (daemons): when launchd loads it
        w.writeEmptyElement(QStringLiteral("true"));
    });
}

QByteArray systemdTaskService(const TaskDef &t)
{
    QStringList parts;
    for (const QString &s : argvOf(t)) parts << systemdArg(s);
    return QStringLiteral("[Unit]\nDescription=%1\n\n[Service]\nType=oneshot\nExecStart=%2\n").arg(systemdText(t.name), parts.join(u' ')).toUtf8();
}

QByteArray systemdTaskTimer(const TaskDef &t)
{
    QString when;
    if (t.trigger == u"daily") when = QStringLiteral("OnCalendar=*-*-* %1:00\nPersistent=true\n").arg(t.at);
    else when = QStringLiteral("OnBootSec=1min\n");   // boot, and logon for user timers: the user manager starts with the session
    return QStringLiteral("[Unit]\nDescription=Timer for %1\n\n[Timer]\n%2\n[Install]\nWantedBy=%3\n")
        .arg(t.name, when, t.user ? QStringLiteral("timers.target") : QStringLiteral("timers.target")).toUtf8();
}

} // namespace updraft::uds::sysrules
