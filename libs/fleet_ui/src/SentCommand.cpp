#include "updraft/fleet_ui/SentCommand.h"

namespace updraft::fleet_ui {

double SentCommand::failureRate(const QJsonObject &c, int *answers)
{
    const int ok = c.value(u"applied").toInt(), bad = c.value(u"failed").toInt();
    if (answers) *answers = ok + bad;
    return ok + bad == 0 ? 0.0 : double(bad) / (ok + bad);
}

bool SentCommand::tripped(const QJsonObject &c)
{
    int n = 0;
    const double r = failureRate(c, &n);
    return n >= kMinAnswers && r >= kFailureThreshold;
}

QString SentCommand::describe(const QJsonObject &c)
{
    const QString action = c.value(u"action").toString(), product = c.value(u"product").toString();
    if (action == u"install") return QStringLiteral("Install %1 %2").arg(product, c.value(u"version").toString());
    if (action == u"rollback") return QStringLiteral("Roll back %1").arg(product);
    if (action == u"uninstall") return QStringLiteral("Remove %1").arg(product);
    if (action == u"check-now") return QStringLiteral("Check now");
    if (action == u"restart") return QStringLiteral("Restart the machine");
    if (action == u"wake") return QStringLiteral("Wake %1").arg(c.value(u"subject").toString());
    if (action == u"collect") return QStringLiteral("Collect files: %1").arg(c.value(u"subject").toString());
    if (action == u"run-script") return QStringLiteral("Run a script");
    if (action == u"fetch") return QStringLiteral("Download %1").arg(c.value(u"file").toString());
    if (action == u"netboot") {
        const QString hosts = c.value(u"hosts").toString();
        return hosts.isEmpty() ? QStringLiteral("Clear network boot") : QStringLiteral("Network boot %1").arg(hosts);
    }
    if (action == u"packages") return QStringLiteral("OS packages: %1").arg(c.value(u"subject").toString());
    if (action == u"vm") return QStringLiteral("VMs: %1").arg(c.value(u"subject").toString());
    if (action == u"desktop") return QStringLiteral("Screen sharing");
    if (action == u"terminal") return QStringLiteral("Terminal %1").arg(c.value(u"subject").toString()).trimmed();
    if (action == u"macro") return QStringLiteral("Macro %1").arg(c.value(u"subject").toString()).trimmed();
    if (action == u"job") return QStringLiteral("Job control: %1").arg(c.value(u"subject").toString());
    return action == u"pause" ? QStringLiteral("Pause") : QStringLiteral("Resume");
}

QString SentCommand::statusText(const QJsonObject &c)
{
    if (tripped(c)) return QStringLiteral("High failure rate");
    if (c.value(u"running").toInt() > 0) return QStringLiteral("Running on %1").arg(c.value(u"running").toInt());
    if (c.value(u"expired").toBool()) return QStringLiteral("Expired");
    return QStringLiteral("In progress");
}

} // namespace updraft::fleet_ui
