#include "updraft/fleet_ui/ResultsDesk.h"
#include "updraft/fleet_ui/FleetEvents.h"
#include "updraft/fleet_ui/RolloutsPage.h"
#include "updraft/fleet_ui/SentCommand.h"

#include <algorithm>
#include <QJsonArray>

namespace updraft::fleet_ui {

ResultsDesk::ResultsDesk(QtFleetClient *client, DialogHost *host, QObject *parent) : QObject(parent), m_client(client), m_host(host)
{
    connect(m_client, &QtFleetClient::commandsChanged, this, &ResultsDesk::lookForComplete);
}

ResultsWindow *ResultsDesk::make()
{
    m_open = new ResultsWindow(m_client, m_host->parent());
    m_host->keep(m_open);
    m_open->show();
    m_open->raise();
    return m_open;
}

ResultsWindow *ResultsDesk::open(const QStringList &commands, const QStringList &machines)
{
    if (m_show) { m_show({commands, machines, {}}); return nullptr; }
    ResultsWindow *w = make();
    w->watcher()->watch(commands);
    w->view()->onlyMachines(machines);
    return w;
}

ResultsWindow *ResultsDesk::openRollout(const QString &id)
{
    const ResultsWatcher::Plan plan = [this, id] { return m_plans ? m_plans(id) : std::nullopt; };
    if (m_show) { m_show({{}, {}, plan}); return nullptr; }
    ResultsWindow *w = make();
    w->watcher()->watchRollout(plan);
    return w;
}

bool ResultsDesk::targets(const QJsonObject &command, const QJsonObject &machine)
{
    const QJsonObject t = command.value(u"targets").toObject();
    if (t.value(u"all").toBool() || t.value(u"machines").toArray().contains(machine.value(u"id"))) return true;
    const QJsonArray groups = t.value(u"host_groups").toArray();
    for (const QJsonValue &g : machine.value(u"host_groups").toArray()) if (groups.contains(g)) return true;
    return false;
}

QList<ResultsDesk::Shared> ResultsDesk::shared(const QJsonArray &commands, const QJsonArray &machines, const QStringList &ids)
{
    QList<QJsonObject> chosen;
    for (const QJsonValue &v : machines) if (ids.contains(v.toObject().value(u"id").toString())) chosen << v.toObject();
    QList<Shared> out;
    for (const QJsonValue &v : commands) {
        const QJsonObject c = v.toObject();
        if (chosen.isEmpty() || !std::all_of(chosen.begin(), chosen.end(), [&c](const QJsonObject &m) { return targets(c, m); })) continue;
        const QDateTime at = QDateTime::fromString(c.value(u"received").toString(), Qt::ISODate).toLocalTime();
        out << Shared{c.value(u"id").toString(), SentCommand::describe(c) + QStringLiteral(", ") + QLocale().toString(at, QLocale::ShortFormat)};
    }
    return out;
}

int ResultsDesk::targeted(const QJsonObject &command, const QJsonArray &machines)
{
    int known = 0;
    for (const QJsonValue &v : machines) known += targets(command, v.toObject());
    return qMax(known, int(command.value(u"targets").toObject().value(u"machines").toArray().size()));
}

bool ResultsDesk::looksComplete(const QJsonObject &c, int targeted)
{
    if (c.value(u"expired").toBool()) return true;
    const int answered = c.value(u"applied").toInt() + c.value(u"refused").toInt() + c.value(u"failed").toInt() + c.value(u"running").toInt();
    return answered >= targeted && c.value(u"running").toInt() == 0 && c.value(u"open").toInt() == 0;
}

// Only a push seen unfinished in this session is news when it finishes; what was over when the console started is not.
void ResultsDesk::lookForComplete()
{
    const QJsonArray machines = m_client->machines();
    if (machines.isEmpty()) return;
    for (const QJsonValue &v : m_client->commands()) {
        const QJsonObject c = v.toObject();
        const QString id = c.value(u"id").toString();
        const int n = targeted(c, machines);
        if (n < 2) continue;
        if (!looksComplete(c, n)) m_waiting.insert(id);
        else if (m_waiting.contains(id) && !m_counting.contains(id)) count(id);
    }
}

// The list says it may be over; the outcomes themselves decide, and give the figures. The output is not asked for.
void ResultsDesk::count(const QString &command)
{
    auto c = std::make_shared<results::Collector>(ResultsWatcher::requests(m_client), results::Collector::Request{{command.toStdString()}, std::nullopt, false});
    m_counting.insert(command, c);
    c->onRound = [this, command, collector = c.get()] {
        const bool over = collector->problem().empty() && collector->report().complete();
        if (over) {
            m_waiting.remove(command);
            emit notificationRaised(notice(command, collector->report()));
        }
        QMetaObject::invokeMethod(this, [this, command] { m_counting.remove(command); }, Qt::QueuedConnection);   // not from its own call
    };
    c->poll();
}

notify::Notification ResultsDesk::notice(const QString &command, const results::Report &r)
{
    const results::Summary s = r.summary();
    const bool good = s.count(results::Row::State::Succeeded) == s.machines;
    return {FleetEvents::kResults, QStringLiteral("done:%1").arg(command), QStringLiteral("%1: finished on %2 machines").arg(QString::fromStdString(r.title)).arg(s.machines),
            QString::fromStdString(s.outcomes()), good ? notify::Severity::Info : notify::Severity::Warning, QStringLiteral("results:%1").arg(command)};
}

} // namespace updraft::fleet_ui
