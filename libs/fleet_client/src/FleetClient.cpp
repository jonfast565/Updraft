#include "updraft/fleet_client/FleetClient.h"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>

namespace updraft::fleet_client {

FleetClient::FleetClient(QNetworkAccessManager *nam, QObject *parent)
    : QObject(parent), m_ownNam(nam ? nullptr : std::make_unique<QNetworkAccessManager>()), m_nam(nam ? nam : m_ownNam.get())
{
    connect(&m_timer, &QTimer::timeout, this, &FleetClient::refresh);
}

QString FleetClient::setServer(const QUrl &base, const QByteArray &adminToken)
{
    const bool local = base.scheme() == u"http" && (base.host() == u"127.0.0.1" || base.host() == u"localhost");
    if (!base.isValid() || base.isRelative() || !(base.scheme() == u"https" || local))
        return QStringLiteral("The server address must be an https URL.");
    if (!base.userInfo().isEmpty()) return QStringLiteral("The server address must not contain a user name or password.");
    if (adminToken.contains('\r') || adminToken.contains('\n')) return QStringLiteral("The admin token must be a single line.");
    m_base = base;
    m_token = adminToken;
    return {};
}

void FleetClient::startPolling(int intervalMs)
{
    m_timer.start(intervalMs);
    refresh();
}

void FleetClient::refresh()
{
    if (!configured()) return;
    fetch(QStringLiteral("/admin/machines"), [this](const QJsonObject &o) { m_machines = o.value(u"machines").toArray(); emit machinesChanged(); });
    fetch(QStringLiteral("/admin/compliance"), [this](const QJsonObject &o) { m_compliance = o; emit complianceChanged(); });
    fetch(QStringLiteral("/admin/fleet"), [this](const QJsonObject &o) { m_fleet = o; emit fleetChanged(); });
    fetch(QStringLiteral("/admin/commands"), [this](const QJsonObject &o) { m_commands = o.value(u"commands").toArray(); emit commandsChanged(); });
}

void FleetClient::request(const QByteArray &method, const QString &path, const QByteArray &body, Callback done)
{
    if (!configured()) { if (done) done(0, {}); return; }
    QNetworkRequest r(m_base.resolved(QUrl(path)));
    r.setHeader(QNetworkRequest::ContentTypeHeader, QByteArray("application/json"));
    r.setRawHeader("Authorization", "Bearer " + m_token);
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);   // the token goes to this server only
    r.setTransferTimeout(15000);
    QNetworkReply *reply = m_nam->sendCustomRequest(r, method, body);
    connect(reply, &QNetworkReply::finished, this, [this, reply, done = std::move(done)] {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        noteStatus(status, reply->error() != QNetworkReply::NoError && status == 0);
        if (done) done(status, QJsonDocument::fromJson(reply->readAll()).object());
    });
}

void FleetClient::fetch(const QString &path, std::function<void(const QJsonObject &)> store)
{
    request("GET", path, {}, [store = std::move(store)](int status, const QJsonObject &body) {
        if (status == 200) store(body);
    });
}

void FleetClient::noteStatus(int status, bool networkError)
{
    if (networkError) return setConnected(false, QStringLiteral("Can't reach the fleet server."));
    if (status == 401) return setConnected(false, QStringLiteral("The server refused the admin token."));
    if (status >= 200 && status < 300) { m_updated = QDateTime::currentDateTime(); return setConnected(true, {}); }
    if (status >= 500) return setConnected(false, QStringLiteral("The fleet server had a problem (HTTP %1).").arg(status));
}

void FleetClient::setConnected(bool ok, const QString &problem)
{
    if (ok == m_connected && problem == m_problem) return;
    m_connected = ok;
    m_problem = problem;
    emit connectionChanged(ok, problem);
}

} // namespace updraft::fleet_client
