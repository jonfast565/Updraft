#include "updraft/fleet_ui/ScriptRun.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/code_edit/ScriptText.h"
#include "updraft/fleet_ui/MachinesModel.h"

#include <algorithm>
#include <QJsonObject>

namespace updraft::fleet_ui
{

using code_edit::ScriptText;
using fleet::ScriptLanguages;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString machineCount(qsizetype n)
{
    return QStringLiteral("%1 machine%2").arg(n).arg(n == 1 ? "" : "s");
}

// The machines `target` names, as far as the console knows them.
QList<QJsonObject> matching(const QJsonArray& machines, const PushTarget& target)
{
    const PushPlan p = PushPlanner::plan(machines, fleet::CommandAction::RunScript, {}, {}, target);
    const QSet<QString> ids =
        QSet<QString>(p.receive.begin(), p.receive.end()) + QSet<QString>(p.waiting.begin(), p.waiting.end());
    QList<QJsonObject> out;

    for (const QJsonValue& v : machines)
    {
        if (ids.contains(v.toObject().value(u"id").toString()))
        {
            out << v.toObject();
        }
    }

    return out;
}

} // namespace

// ---- as typed ------------------------------------------------------------------------------------------------------

QString LimitsText::check(const fleet::ScriptCheck& c)
{
    const auto word = [](const std::string& s)
    {
        return s.find(' ') == std::string::npos ? q(s) : u'"' + q(s) + u'"';
    };

    QString line = q(c.name) + u' ' + q(fleet::Script::kindName(c.kind)) + u' ' + word(c.value);

    for (const std::string& a : c.args)
    {
        line += u' ' + word(a);
    }

    return line;
}

QString LimitsText::checks(const fleet::Script& s)
{
    QStringList lines;

    for (const fleet::ScriptCheck& c : s.checks)
    {
        lines << check(c);
    }

    return lines.join(u'\n');
}

QString LimitsText::arguments(const fleet::Script& s)
{
    QStringList args;

    for (const std::string& a : s.args)
    {
        args << (a.find(' ') == std::string::npos && !a.empty() ? q(a) : u'"' + q(a) + u'"');
    }

    return args.join(u' ');
}

// ---- who it reaches ------------------------------------------------------------------------------------------------

ScriptReach ScriptReach::of(const QJsonArray& machines, const PushTarget& target, const QString& interpreter)
{
    ScriptReach r;

    const auto* language = ScriptLanguages::find(interpreter.toStdString());
    for (const QJsonObject& m : matching(machines, target))
    {
        const QString platform = m.value(u"platform").toString(), presence = m.value(u"presence").toString();
        const bool known = !platform.isEmpty(), can = !known || (language && language->runsOn(platform.toStdString()));
        (!can                                                 ? r.cannot
         : presence == u"Offline" || presence == u"NeverSeen" ? r.offline
                                                              : r.run)
            << MachinesModel::displayName(m);
    }

    return r;
}

QStringList ScriptReach::platforms(const QJsonArray& machines, const PushTarget& target)
{
    QStringList out;

    for (const QJsonObject& m : matching(machines, target))
    {
        if (const QString p = m.value(u"platform").toString(); !p.isEmpty() && !out.contains(p))
        {
            out << p;
        }
    }

    return out;
}

QString ScriptReach::text(const QString& language) const
{
    if (machines() == 0)
    {
        return QStringLiteral("No machines this console knows.");
    }

    QStringList parts{ QStringLiteral("%1 will run it").arg(machineCount(run.size())) };

    if (!offline.isEmpty())
    {
        parts << QStringLiteral("%1 offline (only if back in time)").arg(offline.size());
    }

    if (!cannot.isEmpty())
    {
        parts << QStringLiteral("%1 can't run %2 and will refuse").arg(cannot.size()).arg(language);
    }

    return parts.join(QStringLiteral(" · "));
}

// ---- this session's runs --------------------------------------------------------------------------------------------

QString ScriptRuns::key(const ScriptRunRequest& r, const QString& machine)
{
    fleet::Command
        c; // everything that decides what the script does, as it is approved; the rest of the command is left at its defaults
    c.action = fleet::CommandAction::RunScript;
    c.script = r.script;
    return machine + u'/' + ScriptText::fingerprint(QByteArray::fromStdString(fleet::CommandCodec::encode(c)));
}

void ScriptRuns::sent(const QString& command, const ScriptRunRequest& r)
{
    m_sent.insert(command, r);
}

void ScriptRuns::results(const QString& command, const QJsonArray& machines)
{
    const auto it = m_sent.constFind(command);

    if (it == m_sent.constEnd())
    {
        return;
    }

    for (const QJsonValue& v : machines)
    {
        const QJsonObject m = v.toObject();
        const bool ran = m.value(u"code").toString() == u"started" ||
                         (m.value(u"exit_code").isDouble() && m.value(u"code").toString() != u"start");
        if (m.value(u"outcome").toString() != u"refused" && ran)
        {
            m_ran.insert(key(*it, m.value(u"machine").toString()));
        }
    }
}

bool ScriptRuns::mayRunAgain(const ScriptRunRequest& r) const
{
    if (r.target.all || !r.target.groups.empty() || r.target.machines.size() != 1)
    {
        return false;
    }

    return m_ran.contains(key(r, q(r.target.machines[0])));
}

} // namespace updraft::fleet_ui
