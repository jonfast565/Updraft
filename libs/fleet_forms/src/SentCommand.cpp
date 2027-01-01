#include "updraft/fleet_forms/SentCommand.h"

namespace updraft::fleet_ui
{

double SentCommand::failureRate(const QJsonObject& c, int* answers)
{
    const int ok = c.value(u"applied").toInt();
    const int bad = c.value(u"failed").toInt();

    if (answers)
    {
        *answers = ok + bad;
    }

    return ok + bad == 0 ? 0.0 : double(bad) / (ok + bad);
}

bool SentCommand::tripped(const QJsonObject& c)
{
    int n = 0;
    const double currentFailureRate = failureRate(c, &n);

    return n >= kMinAnswers && currentFailureRate >= kFailureThreshold;
}

QString SentCommand::describe(const QJsonObject& command)
{
    const QString action = command.value(u"action").toString();

    if (action == u"install")
    {
        return QStringLiteral("Install %1 %2")
            .arg(command.value(u"product").toString(), command.value(u"version").toString());
    }

    if (action == u"run-script")
    {
        const QString subject = command.value(u"subject").toString();

        return subject.isEmpty() ? QStringLiteral("Run a script") : QStringLiteral("Scheduled script: %1").arg(subject);
    }

    if (action == u"file-job")
    {
        const QString subject = command.value(u"subject").toString(); // only who may open it knows more

        return subject.isEmpty() ? QStringLiteral("Files on machines") : subject;
    }

    if (action == u"netboot")
    {
        const QString hosts = command.value(u"hosts").toString();

        return hosts.isEmpty() ? QStringLiteral("Clear network boot") : QStringLiteral("Network boot %1").arg(hosts);
    }

    const auto known = words().constFind(action);

    if (known == words().constEnd())
    {
        return QStringLiteral("Unknown command: %1").arg(action); // of a newer version
    }

    if (known->field.isEmpty())
    {
        return known->text;
    }

    const QString text = known->text.arg(command.value(known->field).toString());

    return action == u"terminal" || action == u"macro" ? text.trimmed() : text;
}

const QHash<QString, SentCommand::Words>& SentCommand::words()
{
    static const QHash<QString, Words> all
    {
        {
            "rollback",
            { "Roll back %1", "product" }
        },
        {
            "uninstall",
            { "Remove %1", "product" }
        },
        {
            "check-now",
            { "Check now", {} }
        },
        {
            "restart",
            { "Restart the machine", {} }
        },
        {
            "wake",
            { "Wake %1", "subject" }
        },
        {
            "collect",
            { "Collect files: %1", "subject" }
        },
        {
            "message",
            { "Message: %1", "subject" }
        },
        {
            "local-account",
            { "%1", "subject" }
        },
        {
            "fetch",
            { "Download %1", "file" }
        },
        {
            "packages",
            { "OS packages: %1", "subject" }
        },
        {
            "vm",
            { "VMs: %1", "subject" }
        },
        {
            "desktop",
            { "Screen sharing", {} }
        },
        {
            "terminal",
            { "Terminal %1", "subject" }
        },
        {
            "manage",
            { "Services and logs", {} }
        },
        {
            "files",
            { "Files", {} }
        },
        {
            "macro",
            { "Macro %1", "subject" }
        },
        {
            "job",
            { "Job control: %1", "subject" }
        },
        {
            "pause",
            { "Pause", {} }
        },
        {
            "resume",
            { "Resume", {} }
        }
    };

    return all;
}

} // namespace updraft::fleet_ui
