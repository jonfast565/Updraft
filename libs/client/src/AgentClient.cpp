#include "updraft/client/AgentClient.h"
#include "updraft/core/Progress.h"

#include <cmath>

namespace updraft::client {

TrayState trayStateFor(bool connected, const QJsonObject &st, const QJsonArray &products)
{
    if (!connected) return TrayState::Offline;
    if (!st.value("lastCheckError").toString().isEmpty() && st.value("state").toString() == u"idle") return TrayState::Error;
    if (st.value("paused").toBool()) return TrayState::Paused;
    if (st.value("state").toString() == u"working") return TrayState::Working;
    if (st.value("checking").toBool()) return TrayState::Checking;
    for (const QJsonValue &v : products) {
        const QJsonObject o = v.toObject();
        const QString act = o.value("action").toString();
        if (act == u"upgrade" || act == u"install" || act == u"downgrade") return TrayState::UpdateAvailable;
        if (o.contains(u"pending")) return TrayState::UpdateAvailable;   // downloaded, waiting for approval
    }
    return TrayState::Idle;
}

QString humanBytes(double b)
{
    static const char *u[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    int i = 0;
    while (b >= 1024 && i < 4) { b /= 1024; ++i; }
    return i == 0 ? QStringLiteral("%1 B").arg(qint64(b)) : QStringLiteral("%1 %2").arg(b, 0, 'f', b < 10 ? 2 : 1).arg(QLatin1String(u[i]));
}

QString humanEta(double s)
{
    if (!(s >= 0) || std::isinf(s)) return QStringLiteral("--");
    const qint64 t = qint64(std::ceil(s));
    if (t < 60) return QStringLiteral("%1 s").arg(t);
    if (t < 3600) return QStringLiteral("%1 min %2 s").arg(t / 60).arg(t % 60);
    return QStringLiteral("%1 h %2 min").arg(t / 3600).arg((t % 3600) / 60);
}

QString progressTimeText(const QJsonObject &p)
{
    if (!p.contains("elapsed")) return {};
    QString t = QStringLiteral("%1 elapsed").arg(formatDuration(p.value("elapsed").toDouble()));
    const double left = p.value("remaining").toDouble(-1);
    if (left >= 1) t += QStringLiteral(" · about %1 left").arg(formatDuration(left));
    else if (left >= 0 && p.value("progress").toDouble() >= 0.9) t += QStringLiteral(" · almost done");
    return t;
}

QString trayTooltip(TrayState s, const QJsonObject &st, const QJsonObject &p)
{
    switch (s) {
    case TrayState::Offline: return QStringLiteral("Updraft — update agent not running");
    case TrayState::Idle: return QStringLiteral("Updraft — up to date");
    case TrayState::Checking: return QStringLiteral("Updraft — checking for updates…");
    case TrayState::Paused: return QStringLiteral("Updraft — updates paused");
    case TrayState::UpdateAvailable: return QStringLiteral("Updraft — updates available");
    case TrayState::Error: return QStringLiteral("Updraft — %1").arg(st.value("lastCheckError").toString());
    case TrayState::Working: {
        QString t = QStringLiteral("Updraft — %1 %2 %3 (%4%)")
                        .arg(p.value("kind").toString(), p.value("product").toString(), p.value("version").toString())
                        .arg(int(p.value("progress").toDouble() * 100));
        if (p.value("phase").toString() == u"download" && p.contains("rate")) t += QStringLiteral(" · %1/s").arg(humanBytes(p.value("rate").toDouble()));
        const double left = p.value("remaining").toDouble(-1);
        if (left >= 1) t += QStringLiteral(" · about %1 left").arg(formatDuration(left));
        else if (p.value("phase").toString() == u"download" && p.contains("eta")) t += QStringLiteral(" · download ETA %1").arg(humanEta(p.value("eta").toDouble(-1)));
        return t;
    }
    }
    return {};
}

// Destroying a connected IpcClient emits disconnected(); our handlers must not see it (from the destructor they would run
// on a half-destroyed object, and from tryConnect they would schedule a second reconnect).
void AgentClient::dropIpc()
{
    if (!m_ipc) return;
    disconnect(m_ipc.get(), nullptr, this, nullptr);
    m_ipc.reset();
}

AgentClient::~AgentClient()
{
    dropIpc();
}

AgentClient::AgentClient(QStringList candidates, QObject *parent) : QObject(parent), m_candidates(std::move(candidates))
{
    m_retry.setInterval(3000);
    connect(&m_retry, &QTimer::timeout, this, &AgentClient::tryConnect);
}

void AgentClient::start() { tryConnect(); m_retry.start(); }

void AgentClient::tryConnect()
{
    if (m_connected || m_candidates.isEmpty()) return;
    dropIpc();
    m_ipc = std::make_unique<ipc::IpcClient>();
    connect(m_ipc.get(), &ipc::IpcClient::connected, this, [this] {
        m_connected = true;
        emit connectionChanged(true);
        refresh();
        loadHistory();
        loadJobs();
    });
    connect(m_ipc.get(), &ipc::IpcClient::disconnected, this, [this] {
        if (!m_connected) return;
        m_connected = false;
        m_status = {};
        m_progress = {};
        emit connectionChanged(false);
        emit statusChanged();
        emit progressChanged();
    });
    connect(m_ipc.get(), &ipc::IpcClient::event, this, &AgentClient::onEvent);
    m_ipc->connectTo(m_candidates[m_candidate % m_candidates.size()]);
    ++m_candidate;   // next retry tries the other scope's socket
}

void AgentClient::send(const QString &method, const QJsonObject &params)
{
    if (!m_connected) { emit requestFailed(method, QStringLiteral("not connected to the update agent")); return; }
    m_ipc->call(method, params, [this, method](ipc::Reply r) { if (!r.error.isEmpty()) emit requestFailed(method, r.error); });
}

void AgentClient::refresh()
{
    if (!m_connected) return;
    m_ipc->call("status", {}, [this](ipc::Reply r) { if (r.error.isEmpty()) { m_status = r.result; emit statusChanged(); } });
    m_ipc->call("listProducts", {}, [this](ipc::Reply r) { if (r.error.isEmpty()) { m_products = r.result.value("products").toArray(); emit productsChanged(); } });
}

void AgentClient::loadHistory(int limit)
{
    if (!m_connected) return;
    m_ipc->call("history", {{"limit", limit}}, [this](ipc::Reply r) { if (r.error.isEmpty()) { m_history = r.result.value("events").toArray(); emit historyChanged(); } });
}

void AgentClient::loadJobs(int limit)
{
    if (!m_connected) return;
    m_ipc->call("jobs", {{"limit", limit}}, [this](ipc::Reply r) { if (r.error.isEmpty()) { m_jobs = r.result.value("jobs").toArray(); emit jobsChanged(); } });
}

QJsonObject AgentClient::progressNow() const
{
    QJsonObject p = m_progress;
    if (p.isEmpty() || !m_progressAge.isValid()) return p;
    const double age = m_progressAge.elapsed() / 1000.0;
    if (p.contains("elapsed")) p["elapsed"] = p.value("elapsed").toDouble() + age;
    if (p.value("remaining").toDouble(-1) >= 0) p["remaining"] = std::max(0.0, p.value("remaining").toDouble() - age);
    return p;
}

void AgentClient::onEvent(const QString &name, const QJsonObject &p)
{
    if (name == u"jobProgress") {
        const bool newJob = m_progress.value("job").toInt(-1) != p.value("job").toInt(-2);
        m_progress = p;
        m_progressAge.start();
        emit progressChanged();
        if (newJob) loadJobs();   // the running job appears in the list
    }
    else if (name == u"jobFinished") { m_progress = {}; emit progressChanged(); emit jobFinished(p); refresh(); loadHistory(); loadJobs(); }
    else if (name == u"stateChanged") { m_status = p; emit statusChanged(); m_ipc->call("listProducts", {}, [this](ipc::Reply r) { if (r.error.isEmpty()) { m_products = r.result.value("products").toArray(); emit productsChanged(); } }); }
    else if (name == u"updateReady") { emit updateReady(p); refresh(); }
    else if (name == u"approvalNeeded") { emit approvalNeeded(p); refresh(); }
    else if (name == u"log") loadHistory();
    else if (name == u"policyUpdated" || name == u"checkStarted") refresh();
}

} // namespace updraft::client
