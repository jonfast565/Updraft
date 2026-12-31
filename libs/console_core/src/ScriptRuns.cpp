#include "updraft/console_core/ScriptRuns.h"

#include "updraft/base/Text.h"
#include "updraft/code_edit/ScriptText.h"
#include "updraft/console_core/RunText.h"
#include "updraft/console_core/ScriptRunRequest.h"
#include "updraft/fleet/CommandCodec.h"

#include <QJsonObject>

namespace updraft::fleet_ui
{

using code_edit::ScriptText;

QString ScriptRuns::key(const ScriptRunRequest& r, const QString& machine)
{
    fleet::Command
        // everything that decides what the script does, as it is approved; the rest of the command is left at its
        // defaults
        command;
    command.action = fleet::CommandAction::RunScript;
    command.script = r.script;
    return machine + u'/' + ScriptText::fingerprint(QByteArray::fromStdString(fleet::CommandCodec::encode(command)));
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
        const QJsonObject object = v.toObject();
        const bool ran = object.value(u"code").toString() == u"started" ||
                         (object.value(u"exit_code").isDouble() && object.value(u"code").toString() != u"start");
        if (object.value(u"outcome").toString() != u"refused" && ran)
        {
            m_ran.insert(key(*it, object.value(u"machine").toString()));
        }
    }
}

bool ScriptRuns::mayRunAgain(const ScriptRunRequest& r) const
{
    if (r.target.all || !r.target.groups.empty() || r.target.machines.size() != 1)
    {
        return false;
    }

    return m_ran.contains(key(r, RunText::q(r.target.machines[0])));
}

} // namespace updraft::fleet_ui
