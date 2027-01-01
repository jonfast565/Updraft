#include "updraft/fleet_forms/JobControls.h"

#include "updraft/fleet_forms/ResultText.h"
#include "updraft/fleet_forms/SentCommand.h"

#include <QHash>
#include <QStringList>

namespace updraft::fleet_ui
{

using Op = fleet::JobControl::Op;

bool JobControls::scheduled(const QJsonObject& job)
{
    const QString code = job.value(u"code").toString();

    return job.value(u"outcome").toString() == u"applied" && (code == u"scheduled" || code == u"task-paused");
}

bool JobControls::standsForRuns(const QJsonObject& job)
{
    const QString code = job.value(u"code").toString();

    return code == u"scheduled" || code.startsWith(u"task-");
}

bool JobControls::ended(const QJsonObject& job)
{
    static const QStringList over{ "succeeded", "failed", "rolledback", "held", "handed-off" };

    if (scheduled(job))
    {
        return false; // its result is final, and it goes on
    }

    return job.value(u"final").toBool() || job.value(u"outcome").toString() == u"refused" ||
           over.contains(job.value(u"install").toString());
}

bool JobControls::paused(const QJsonObject& job)
{
    return job.value(u"code").toString() == u"paused" || job.value(u"code").toString() == u"task-paused" ||
           job.value(u"install").toString() == u"paused";
}

QString JobControls::opText(Op op)
{
    return op == Op::Stop    ? QStringLiteral("Stop")
           : op == Op::Pause ? QStringLiteral("Pause")
                             : QStringLiteral("Resume");
}

JobControls::Allowed JobControls::of(const QJsonObject& job)
{
    using Rule = Allowed (*)(const QJsonObject&);

    static const QHash<QString, Rule> rules
    {
        {
            "run-script",
            &JobControls::anyTime
        },
        {
            "fetch",
            &JobControls::anyTime
        },
        {
            "file-job",
            &JobControls::anyTime
        },
        {
            "install",
            &JobControls::anyTime
        },
        {
            "rollback",
            &JobControls::anyTime
        },
        {
            "uninstall",
            &JobControls::anyTime
        },
        {
            "packages",
            &JobControls::whileWaiting
        },
        {
            "restart",
            &JobControls::onlyStop
        },
        {
            "collect",
            &JobControls::onlyStop
        },
        {
            "vm",
            &JobControls::neverForVms
        }
    };

    if (job.isEmpty())
    {
        return {};
    }

    if (ended(job))
    {
        return
        {
            false,
            false,
            false,
            QStringList{ QStringLiteral("It has ended."), ResultText::reason(job) }.join(u' ').trimmed()
        };
    }

    const auto rule = rules.constFind(job.value(u"action").toString());

    if (rule == rules.constEnd())
    {
        return { false, false, false, QStringLiteral("This kind of job cannot be stopped or paused.") };
    }

    return (*rule)(job);
}

JobControls::Allowed JobControls::anyTime(const QJsonObject& job)
{
    return { true, !paused(job), paused(job), {} };
}

JobControls::Allowed JobControls::whileWaiting(const QJsonObject& job)
{
    if (job.value(u"code").toString() == u"queued" || paused(job))
    {
        return anyTime(job);
    }

    return { false, false, false, QStringLiteral("A package manager can be stopped only while it waits.") };
}

JobControls::Allowed JobControls::onlyStop(const QJsonObject&)
{
    return { true, false, false, {} };
}

JobControls::Allowed JobControls::neverForVms(const QJsonObject&)
{
    return { false, false, false, QStringLiteral("VM commands can't be interrupted; use the machine's VM controls.") };
}

QList<QJsonObject> JobControls::fit(Op op, const QList<QJsonObject>& jobs)
{
    QList<QJsonObject> out;

    for (const QJsonObject& j : jobs)
    {
        const Allowed allowed = of(j);
        if (op == Op::Stop ? allowed.stop : op == Op::Pause ? allowed.pause : allowed.resume)
        {
            out << j;
        }
    }

    return out;
}

QString JobControls::describe(const QJsonObject& job)
{
    const QString action = job.value(u"action").toString();
    const QString subject = job.value(u"subject").toString();

    if (action == u"run-script")
    {
        return subject.isEmpty() ? QStringLiteral("Script") : subject; // the name of its schedule
    }

    QJsonObject object = job; // the rollouts list names the subject by action

    object.insert(QStringLiteral("file"), subject);
    object.insert(QStringLiteral("hosts"), subject);
    object.insert(QStringLiteral("product"),
                  action == u"install" || action == u"rollback" || action == u"uninstall" ? subject : QString());
    return SentCommand::describe(object);
}

} // namespace updraft::fleet_ui
