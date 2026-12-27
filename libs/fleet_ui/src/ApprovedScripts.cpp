#include "updraft/fleet_ui/ApprovedScripts.h"

#include <QJsonArray>
#include <QStringList>

namespace updraft::fleet_ui
{

std::optional<ApprovedScripts::Entry> ApprovedScripts::find(const QString& command) const
{
    const auto it = m_entries.constFind(command);
    return it == m_entries.constEnd() ? std::nullopt : std::optional<Entry>(*it);
}

// What a reader may believe about the text: the server's copy is only a copy; the console vouches for what it approved itself.
ScriptOrigin::Source ScriptOrigin::of(const QJsonObject& answer,
                                      const std::optional<ApprovedScripts::Entry>& approvedHere)
{
    const QJsonObject script = answer.value(u"script").toObject();

    if (!approvedHere)
    {
        return script.isEmpty() ? Source::None : Source::Server;
    }

    if (script.isEmpty())
    {
        return Source::Console;
    }

    if (script.value(u"body").toString() != approvedHere->body)
    {
        return Source::Mismatch;
    }

    if (!approvedHere->whole)
    {
        return Source::Console;
    }

    const auto wire = [](const fleet::Script& s)
    {
        fleet::Command c;
        c.action = fleet::CommandAction::RunScript;
        c.script = s;
        return fleet::CommandCodec::encode(c);
    };

    return wire(ScriptOrigin::script(script)) == wire(*approvedHere->whole)
               ? Source::Console
               : Source::Mismatch; // the arguments and checks as well
}

fleet::Script ScriptOrigin::script(const QJsonObject& o)
{
    fleet::Script s;
    s.interpreter = o.value(u"interpreter").toString().toStdString();
    s.body = o.value(u"body").toString().toStdString();
    s.timeoutSec = o.value(u"timeout_sec").toInt(fleet::Script::kDefaultTimeoutSec);

    for (const QJsonValue& a : o.value(u"args").toArray())
    {
        s.args.push_back(a.toString().toStdString());
    }

    for (const QJsonValue& v : o.value(u"checks").toArray())
    {
        const QJsonObject c = v.toObject();
        const auto kind = fleet::Script::kindFromName(c.value(u"kind").toString().toStdString());

        if (!kind)
        {
            continue;
        }

        fleet::ScriptCheck check
        {
            c.value(u"name").toString().toStdString(),
            *kind,
            c.value(u"value").toString().toStdString(),
            {}
        };

        for (const QJsonValue& a : c.value(u"args").toArray())
        {
            check.args.push_back(a.toString().toStdString());
        }

        s.checks.push_back(std::move(check));
    }

    return s;
}

QString ScriptOrigin::text(Source s)
{
    switch (s)
    {
    case Source::Console:
        return QStringLiteral("Approved by this console: this is the text it approved.");
    case Source::Mismatch:
        return QStringLiteral("The server's copy differs. This is what this console approved.");
    case Source::Server:
        return QStringLiteral("The server's copy, which this console cannot verify.");
    case Source::None:
        break;
    }

    return {};
}

QString ScriptOrigin::meta(const QJsonObject& s)
{
    QStringList parts{ s.value(u"interpreter").toString() };

    const int args = int(s.value(u"args").toArray().size());
    if (args > 0)
    {
        parts << QStringLiteral("%1 argument%2").arg(args).arg(args == 1 ? QString() : QStringLiteral("s"));
    }

    if (s.value(u"timeout_sec").isDouble())
    {
        parts << QStringLiteral("timeout %1 min").arg(s.value(u"timeout_sec").toInt() / 60);
    }

    QStringList checks;

    for (const QJsonValue& c : s.value(u"checks").toArray())
    {
        checks << c.toObject().value(u"name").toString();
    }

    if (!checks.isEmpty())
    {
        parts << QStringLiteral("checks: %1").arg(checks.join(QStringLiteral(", ")));
    }

    parts.removeAll(QString());
    return parts.join(QStringLiteral(" · "));
}

} // namespace updraft::fleet_ui
