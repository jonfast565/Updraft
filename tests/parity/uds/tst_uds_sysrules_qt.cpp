#include "updraft/base/Process.h"
#include "updraft/uds/Strings.h"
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
namespace reference
{

struct FirewallRule
{
    QString name;
    QString program; // executable the rule applies to (may be empty when a port is given)
    int port = 0;    // 0 = any port
    QString proto = QStringLiteral("tcp");
};

struct TaskDef
{
    QString name;
    QString command;
    QString args;
    QString trigger = QStringLiteral("logon"); // logon | boot | daily
    QString at = QStringLiteral("03:00");      // HH:MM, daily only
    bool user = true;                          // per-user (no admin) instead of system-wide
};

// Command lines (program + arguments) that add / remove the rule; `os` is windows | macos | linux. `*note` explains
// what could not be expressed (e.g. program-only rules on Linux).
QList<QStringList> firewallAdd(const QString& os, const FirewallRule& r, QString* note);
QList<QStringList> firewallRemove(const QString& os, const FirewallRule& r);

QList<QStringList> windowsTaskCreate(const TaskDef& t);
QList<QStringList> windowsTaskDelete(const QString& name);
QByteArray launchdTaskPlist(const TaskDef& t);

// A launchd property list: Label and ProgramArguments, then whatever `rest` writes into the same dict.
class LaunchdPlist
{
public:
    static QByteArray build(const QString& label, const QStringList& argv,
                            const std::function<void(QXmlStreamWriter&)>& rest);
};

QByteArray systemdTaskService(const TaskDef& t);
QByteArray systemdTaskTimer(const TaskDef& t);

bool validTime(const QString& hhmm);

// Text written into unit files, .desktop entries and shell scripts may come from the user (custom page answers,
// --set). A control character (a line break would start a new key or command) is refused by the ops; everything else
// is quoted for the format it lands in.
bool hasControlChars(const QString& s);
QString systemdArg(const QString& arg);     // one ExecStart= word
QString systemdText(const QString& text);   // Description= (specifiers escaped)
QString desktopExecArg(const QString& arg); // one Exec= word of a .desktop entry
QString shellArg(const QString& arg);       // one POSIX sh word

} // namespace updraft::uds::sysrules

namespace reference
{

bool validTime(const QString& t)
{
    static const QRegularExpression re(
        QRegularExpression::anchoredPattern(QStringLiteral("([01]\\d|2[0-3]):[0-5]\\d")));
    return re.match(t).hasMatch();
}

bool hasControlChars(const QString& s)
{
    for (const QChar c : s)
    {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f)
        {
            return true;
        }
    }

    return false;
}

QString systemdArg(const QString& arg)
{
    QString r = arg;
    r.replace(u'\\', QStringLiteral("\\\\"))
        .replace(u'"', QStringLiteral("\\\""))
        .replace(u'%', QStringLiteral("%%"))
        .replace(u'$', QStringLiteral("$$"));
    return u'"' + r + u'"';
}

QString systemdText(const QString& text)
{
    return QString(text).replace(u'%', QStringLiteral("%%"));
}

QString desktopExecArg(const QString& arg)
{
    static const QRegularExpression plain(QStringLiteral("\\A[A-Za-z0-9/._+:,@%-]+\\z"));
    if (plain.match(arg).hasMatch())
    {
        return QString(arg).replace(u'%', QStringLiteral("%%"));
    }

    // Desktop Entry spec: inside double quotes, escape " ` $ and \ with a backslash; then the key's own \ escaping doubles every backslash
    QString r;

    for (const QChar c : arg)
    {
        if (c == u'"' || c == u'`' || c == u'$' || c == u'\\')
        {
            r += u'\\';
        }

        r += c;
    }

    r.replace(u'\\', QStringLiteral("\\\\"));
    r.replace(u'%', QStringLiteral("%%"));
    return u'"' + r + u'"';
}

QString shellArg(const QString& arg)
{
    return u'\'' + QString(arg).replace(u'\'', QStringLiteral("'\\''")) + u'\'';
}

namespace
{

QString nativePath(const QString& p)
{
    return QDir::toNativeSeparators(p);
}

QString quoteWin(const QString& s)
{
    return QStringLiteral("\"%1\"").arg(s);
}

QStringList argvOf(const TaskDef& t)
{
    QStringList v{ t.command };

    if (!t.args.trimmed().isEmpty())
    {
        v += QProcess::splitCommand(t.args);
    }

    return v;
}

} // namespace

QList<QStringList> firewallAdd(const QString& os, const FirewallRule& r, QString* note)
{
    if (os == u"windows")
    {
        QStringList a
        {
            QStringLiteral("netsh"), QStringLiteral("advfirewall"), QStringLiteral("firewall"), QStringLiteral("add"),
            QStringLiteral("rule"), QStringLiteral("name=") + r.name, QStringLiteral("dir=in"),
            QStringLiteral("action=allow"), QStringLiteral("enable=yes")
        };

        if (!r.program.isEmpty())
        {
            a << QStringLiteral("program=") + nativePath(r.program);
        }

        if (r.port > 0)
        {
            a << QStringLiteral("protocol=") + r.proto.toUpper() << QStringLiteral("localport=%1").arg(r.port);
        }

        return { a };
    }

    if (os == u"macos")
    {
        if (r.port > 0 && note)
        {
            *note = QStringLiteral("the macOS application firewall filters by program, not port; the port was ignored");
        }

        if (r.program.isEmpty())
        {
            if (note)
            {
                *note = QStringLiteral("macOS firewall rules need a program");
            }

            return {};
        }

        const QString tool = QStringLiteral("/usr/libexec/ApplicationFirewall/socketfilterfw");
        return { { tool, QStringLiteral("--add"), r.program }, { tool, QStringLiteral("--unblockapp"), r.program } };
    }

    // linux: ufw or firewalld, whichever is installed
    if (r.port <= 0)
    {
        if (note)
        {
            *note = QStringLiteral("Linux firewalls filter by port; give /port (program-only rule skipped)");
        }

        return {};
    }

    const QString spec = QStringLiteral("%1/%2").arg(r.port).arg(r.proto);

    if (!QStandardPaths::findExecutable(QStringLiteral("ufw")).isEmpty())
    {
        return { { QStringLiteral("ufw"), QStringLiteral("allow"), spec } };
    }

    if (!QStandardPaths::findExecutable(QStringLiteral("firewall-cmd")).isEmpty())
    {
        return
        {
            {
                QStringLiteral("firewall-cmd"), QStringLiteral("--permanent"), QStringLiteral("--add-port=") + spec
            },
            { QStringLiteral("firewall-cmd"), QStringLiteral("--reload") }
        };
    }

    if (note)
    {
        *note = QStringLiteral("no supported firewall (ufw, firewalld) found; nothing changed");
    }

    return {};
}

QList<QStringList> firewallRemove(const QString& os, const FirewallRule& r)
{
    if (os == u"windows")
    {
        return
        {
            {
                QStringLiteral("netsh"), QStringLiteral("advfirewall"), QStringLiteral("firewall"),
                QStringLiteral("delete"), QStringLiteral("rule"), QStringLiteral("name=") + r.name
            }
        };
    }

    if (os == u"macos")
    {
        if (r.program.isEmpty())
        {
            return {};
        }

        return
        {
            {
                QStringLiteral("/usr/libexec/ApplicationFirewall/socketfilterfw"), QStringLiteral("--remove"), r.program
            }
        };
    }

    if (r.port <= 0)
    {
        return {};
    }

    const QString spec = QStringLiteral("%1/%2").arg(r.port).arg(r.proto);

    if (!QStandardPaths::findExecutable(QStringLiteral("ufw")).isEmpty())
    {
        return { { QStringLiteral("ufw"), QStringLiteral("delete"), QStringLiteral("allow"), spec } };
    }

    if (!QStandardPaths::findExecutable(QStringLiteral("firewall-cmd")).isEmpty())
    {
        return
        {
            {
                QStringLiteral("firewall-cmd"), QStringLiteral("--permanent"), QStringLiteral("--remove-port=") + spec
            },
            { QStringLiteral("firewall-cmd"), QStringLiteral("--reload") }
        };
    }

    return {};
}

QList<QStringList> windowsTaskCreate(const TaskDef& t)
{
    QString tr = quoteWin(nativePath(t.command));

    if (!t.args.trimmed().isEmpty())
    {
        tr += u' ' + t.args;
    }

    QStringList a
    {
        QStringLiteral("schtasks"), QStringLiteral("/Create"), QStringLiteral("/TN"), t.name, QStringLiteral("/TR"), tr,
        QStringLiteral("/F")
    };

    if (t.trigger == u"boot")
    {
        a << QStringLiteral("/SC") << QStringLiteral("ONSTART");
    }
    else if (t.trigger == u"daily")
    {
        a << QStringLiteral("/SC") << QStringLiteral("DAILY") << QStringLiteral("/ST") << t.at;
    }
    else
    {
        a << QStringLiteral("/SC") << QStringLiteral("ONLOGON");
    }

    if (!t.user)
    {
        a << QStringLiteral("/RU") << QStringLiteral("SYSTEM");
    }

    return { a };
}

QList<QStringList> windowsTaskDelete(const QString& name)
{
    return
    {
        {
            QStringLiteral("schtasks"), QStringLiteral("/Delete"), QStringLiteral("/TN"), name, QStringLiteral("/F")
        }
    };
}

QByteArray LaunchdPlist::build(const QString& label, const QStringList& argv,
                               const std::function<void(QXmlStreamWriter&)>& rest)
{
    QByteArray out;
    QXmlStreamWriter w(&out);
    w.setAutoFormatting(true);
    w.writeStartDocument();
    w.writeDTD(QStringLiteral(
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">"));
    w.writeStartElement(QStringLiteral("plist"));
    w.writeAttribute(QStringLiteral("version"), QStringLiteral("1.0"));
    w.writeStartElement(QStringLiteral("dict"));
    w.writeTextElement(QStringLiteral("key"), QStringLiteral("Label"));
    w.writeTextElement(QStringLiteral("string"), label);
    w.writeTextElement(QStringLiteral("key"), QStringLiteral("ProgramArguments"));
    w.writeStartElement(QStringLiteral("array"));

    for (const QString& s : argv)
    {
        w.writeTextElement(QStringLiteral("string"), s);
    }

    w.writeEndElement();
    rest(w);
    w.writeEndElement();
    w.writeEndElement();
    w.writeEndDocument();
    return out;
}

QByteArray launchdTaskPlist(const TaskDef& t)
{
    return LaunchdPlist::build(
        t.name, argvOf(t),
        [&t](QXmlStreamWriter& w)
        {
            if (t.trigger == u"daily")
            {
                w.writeTextElement(QStringLiteral("key"), QStringLiteral("StartCalendarInterval"));
                w.writeStartElement(QStringLiteral("dict"));
                w.writeTextElement(QStringLiteral("key"), QStringLiteral("Hour"));
                w.writeTextElement(QStringLiteral("integer"), QString::number(t.at.section(u':', 0, 0).toInt()));
                w.writeTextElement(QStringLiteral("key"), QStringLiteral("Minute"));
                w.writeTextElement(QStringLiteral("integer"), QString::number(t.at.section(u':', 1, 1).toInt()));
                w.writeEndElement();
                return;
            }

            w.writeTextElement(QStringLiteral("key"),
                               QStringLiteral("RunAtLoad")); // logon (agents) / boot (daemons): when launchd loads it
            w.writeEmptyElement(QStringLiteral("true"));
        });
}

QByteArray systemdTaskService(const TaskDef& t)
{
    QStringList parts;

    for (const QString& s : argvOf(t))
    {
        parts << systemdArg(s);
    }

    return QStringLiteral("[Unit]\nDescription=%1\n\n[Service]\nType=oneshot\nExecStart=%2\n")
        .arg(systemdText(t.name), parts.join(u' '))
        .toUtf8();
}

QByteArray systemdTaskTimer(const TaskDef& t)
{
    QString when;

    if (t.trigger == u"daily")
    {
        when = QStringLiteral("OnCalendar=*-*-* %1:00\nPersistent=true\n").arg(t.at);
    }
    else
    {
        when = QStringLiteral(
            "OnBootSec=1min\n"); // boot, and logon for user timers: the user manager starts with the session
    }

    return QStringLiteral("[Unit]\nDescription=Timer for %1\n\n[Timer]\n%2\n[Install]\nWantedBy=%3\n")
        .arg(t.name, when, t.user ? QStringLiteral("timers.target") : QStringLiteral("timers.target"))
        .toUtf8();
}

} // namespace updraft::uds::sysrules

using updraft::uds::FirewallRule;
using updraft::uds::SystemRules;
using updraft::uds::TaskDef;

namespace
{

// The XML a document holds, read by Qt's parser: elements, attributes and leaf text, without the indentation, so the
// old writer's output and pugixml's can be compared.
QStringList tokens(const QByteArray& doc)
{
    QStringList out;
    QXmlStreamReader r(doc);

    QString text;
    while (!r.atEnd())
    {
        r.readNext();

        if (r.isDTD())
        {
            out << "dtd " + r.text().toString();
        }
        else if (r.isStartElement())
        {
            QString t = "<" + r.qualifiedName().toString();

            for (const QXmlStreamAttribute& a : r.attributes())
            {
                t += " " + a.qualifiedName().toString() + "=" + a.value().toString();
            }

            out << t;
            text.clear();
        }
        else if (r.isCharacters())
        {
            text += r.text().toString();
        }
        else if (r.isEndElement())
        {
            if (!out.isEmpty() && out.last().startsWith("<" + r.qualifiedName().toString()))
            {
                out << "text " + text;
            }

            out << "</" + r.qualifiedName().toString();
            text.clear();
        }
    }

    if (r.hasError())
    {
        out << "error " + r.errorString();
    }

    return out;
}

QList<QStringList> qt(const SystemRules::Commands& c)
{
    QList<QStringList> out;

    for (const auto& cmd : c)
    {
        QStringList l;

        for (const auto& w : cmd)
        {
            l << QString::fromStdString(w);
        }

        out << l;
    }

    return out;
}

} // namespace

class TstUdsSysRules : public QObject
{
public:
    void matchesTheQtGenerators()
    {
        const QStringList pieces =
        {
            "a", "B", " ", "\"", "'", "\\", "$", "%", "`", "/", "C:/x y/z.exe", "\t", "\n", "\x7f", "\u00a0", "\u00e9",
            "\U0001F600", "--flag", "\"quoted arg\"", "03:00", "23:59", "24:00", "", "logon", "boot", "daily", "<&>"
        };

        QRandomGenerator rng(1912);
        const auto text = [&]
        {
            QString s;

            for (int i = int(rng.bounded(5)); i > 0; --i)
            {
                s += pieces[int(rng.bounded(pieces.size()))];
            }

            return s;
        };

        for (int round = 0; round < 20000; ++round)
        {
            const QString a = text();
            const std::string s = a.toStdString();
            UPDRAFT_COMPARE(SystemRules::validTime(s), reference::validTime(a));
            UPDRAFT_COMPARE(SystemRules::hasControlChars(s), reference::hasControlChars(a));
            UPDRAFT_COMPARE(QString::fromStdString(SystemRules::systemdArg(s)), reference::systemdArg(a));
            UPDRAFT_COMPARE(QString::fromStdString(SystemRules::systemdText(s)), reference::systemdText(a));
            UPDRAFT_COMPARE(QString::fromStdString(SystemRules::desktopExecArg(s)), reference::desktopExecArg(a));
            UPDRAFT_COMPARE(QString::fromStdString(SystemRules::shellArg(s)), reference::shellArg(a));

            const char* oses[] = { "windows", "macos", "linux" };
            const QString os = oses[rng.bounded(3)];
            const int port = int(rng.bounded(3)) == 0 ? 0 : int(rng.bounded(65536));
            const QString proto = rng.bounded(2) ? "tcp" : "udp";
            const QString name = text(), program = rng.bounded(3) == 0 ? QString() : text();

            reference::FirewallRule qr
            {
                name,
                program,
                port,
                proto
            };

            const FirewallRule sr
            {
                name.toStdString(),
                program.toStdString(),
                port,
                proto.toStdString()
            };

            QString qnote;
            std::string snote;
            UPDRAFT_COMPARE(qt(SystemRules::firewallAdd(os.toStdString(), sr, &snote)),
                            reference::firewallAdd(os, qr, &qnote));
            UPDRAFT_COMPARE(QString::fromStdString(snote), qnote);
            UPDRAFT_COMPARE(qt(SystemRules::firewallRemove(os.toStdString(), sr)), reference::firewallRemove(os, qr));

            reference::TaskDef qt_;
            qt_.name = text();
            qt_.command = text();
            qt_.args = text();
            const char* triggers[] = { "logon", "boot", "daily" };
            qt_.trigger = triggers[rng.bounded(3)];
            qt_.at = rng.bounded(2) ? "04:30" : "23:05";
            qt_.user = rng.bounded(2);

            const TaskDef st
            {
                qt_.name.toStdString(),
                qt_.command.toStdString(),
                qt_.args.toStdString(),
                qt_.trigger.toStdString(),
                qt_.at.toStdString(),
                qt_.user
            };

            // where a script and Windows read a quotation mark differently, the arguments are written Windows' way
            reference::TaskDef native = qt_;
            native.args = QString::fromStdString(updraft::uds::Strings::windowsCommand(st.args));
            UPDRAFT_COMPARE(qt(SystemRules::windowsTaskCreate(st)), reference::windowsTaskCreate(native));
            UPDRAFT_COMPARE(qt(SystemRules::windowsTaskDelete(st.name)), reference::windowsTaskDelete(qt_.name));

            // an empty word ("") is kept; Qt drops it, so there is nothing to compare with
            const auto words = updraft::base::Process::splitCommand(st.args);
            if (std::find(words.begin(), words.end(), std::string()) != words.end())
            {
                continue;
            }

            std::string error;
            const std::string plist = SystemRules::launchdTaskPlist(st, &error);
            REQUIRE_MESSAGE(!plist.empty(), error.c_str());
            UPDRAFT_COMPARE(tokens(QByteArray::fromStdString(plist)), tokens(reference::launchdTaskPlist(qt_)));
            UPDRAFT_COMPARE(QByteArray::fromStdString(SystemRules::systemdTaskService(st)),
                            reference::systemdTaskService(qt_));
            UPDRAFT_COMPARE(QByteArray::fromStdString(SystemRules::systemdTaskTimer(st)),
                            reference::systemdTaskTimer(qt_));
        }
    }
};

UPDRAFT_CASE(TstUdsSysRules, matchesTheQtGenerators)
