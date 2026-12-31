#include "updraft/console_core/ScriptOrigin.h"

#include "updraft/console_core/ApprovedScripts.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandCodec.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QStringList>

namespace updraft::fleet_ui
{

// What a reader may believe about the text: the server's copy is only a copy; the console vouches for what it approved
// itself.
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
        fleet::Command command;
        command.action = fleet::CommandAction::RunScript;
        command.script = s;

        return fleet::CommandCodec::encode(command);
    };

    return wire(ScriptOrigin::script(script)) == wire(*approvedHere->whole)
               ? Source::Console
               : Source::Mismatch; // the arguments and checks as well
}

fleet::Script ScriptOrigin::script(const QJsonObject& o)
{
    fleet::Script script;
    script.interpreter = o.value(u"interpreter").toString().toStdString();
    script.body = o.value(u"body").toString().toStdString();
    script.timeoutSec = o.value(u"timeout_sec").toInt(fleet::Script::kDefaultTimeoutSec);

    for (const QJsonValue& a : o.value(u"args").toArray())
    {
        script.args.push_back(a.toString().toStdString());
    }

    for (const QJsonValue& v : o.value(u"checks").toArray())
    {
        const QJsonObject object = v.toObject();
        const auto kind = fleet::Script::kindFromName(object.value(u"kind").toString().toStdString());

        if (!kind)
        {
            continue;
        }

        fleet::ScriptCheck check
        {
            object.value(u"name").toString().toStdString(),
            *kind,
            object.value(u"value").toString().toStdString(),
            {}
        };

        for (const QJsonValue& a : object.value(u"args").toArray())
        {
            check.args.push_back(a.toString().toStdString());
        }

        script.checks.push_back(std::move(check));
    }

    return script;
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
