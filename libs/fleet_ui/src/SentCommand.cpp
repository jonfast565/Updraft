#include "updraft/fleet_ui/SentCommand.h"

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

QString SentCommand::describe(const QJsonObject& c)
{
    const QString action = c.value(u"action").toString();
    const QString product = c.value(u"product").toString();

    if (action == u"install")
    {
        return QStringLiteral("Install %1 %2").arg(product, c.value(u"version").toString());
    }

    if (action == u"rollback")
    {
        return QStringLiteral("Roll back %1").arg(product);
    }

    if (action == u"uninstall")
    {
        return QStringLiteral("Remove %1").arg(product);
    }

    if (action == u"check-now")
    {
        return QStringLiteral("Check now");
    }

    if (action == u"restart")
    {
        return QStringLiteral("Restart the machine");
    }

    if (action == u"wake")
    {
        return QStringLiteral("Wake %1").arg(c.value(u"subject").toString());
    }

    if (action == u"collect")
    {
        return QStringLiteral("Collect files: %1").arg(c.value(u"subject").toString());
    }

    const QString subject = c.value(u"subject").toString();

    if (action == u"run-script")
    {
        return subject.isEmpty() ? QStringLiteral("Run a script") : QStringLiteral("Scheduled script: %1").arg(subject);
    }

    if (action == u"message")
    {
        return QStringLiteral("Message: %1").arg(subject);
    }

    if (action == u"local-account")
    {
        return subject;
    }

    if (action == u"fetch")
    {
        return QStringLiteral("Download %1").arg(c.value(u"file").toString());
    }

    if (action == u"netboot")
    {
        const QString hosts = c.value(u"hosts").toString();
        return hosts.isEmpty() ? QStringLiteral("Clear network boot") : QStringLiteral("Network boot %1").arg(hosts);
    }

    if (action == u"packages")
    {
        return QStringLiteral("OS packages: %1").arg(c.value(u"subject").toString());
    }

    if (action == u"vm")
    {
        return QStringLiteral("VMs: %1").arg(c.value(u"subject").toString());
    }

    if (action == u"desktop")
    {
        return QStringLiteral("Screen sharing");
    }

    if (action == u"terminal")
    {
        return QStringLiteral("Terminal %1").arg(c.value(u"subject").toString()).trimmed();
    }

    if (action == u"manage")
    {
        return QStringLiteral("Services and logs");
    }

    if (action == u"macro")
    {
        return QStringLiteral("Macro %1").arg(c.value(u"subject").toString()).trimmed();
    }

    if (action == u"job")
    {
        return QStringLiteral("Job control: %1").arg(c.value(u"subject").toString());
    }

    return action == u"pause" ? QStringLiteral("Pause") : QStringLiteral("Resume");
}

} // namespace updraft::fleet_ui
