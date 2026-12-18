#pragma once
#include "updraft/fleet_client/Export.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <functional>

namespace updraft::fleet_client {

// GUI-free client of updraft-fleet-server's admin API. It polls the four lists the console shows, keeps the latest of
// each, and says whether the server could be reached. Writes (rules, commands) go through request().
class UPDRAFT_FLEET_CLIENT_EXPORT FleetClient : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(int status, const QJsonObject &body)>;

    explicit FleetClient(QNetworkAccessManager *nam = nullptr, QObject *parent = nullptr);

    // https, or http to localhost (tests, local servers). Returns an empty string when accepted, else why not.
    QString setServer(const QUrl &base, const QByteArray &adminToken);
    bool configured() const { return m_base.isValid() && !m_token.isEmpty(); }
    QUrl server() const { return m_base; }

    void startPolling(int intervalMs = 15000);
    void stopPolling() { m_timer.stop(); }
    void refresh();
    void request(const QByteArray &method, const QString &path, const QByteArray &body, Callback done);

    QJsonArray machines() const { return m_machines; }          // GET /admin/machines
    QJsonObject compliance() const { return m_compliance; }     // GET /admin/compliance
    QJsonObject fleet() const { return m_fleet; }               // GET /admin/fleet (per product versions, failures, rollouts)
    QJsonArray commands() const { return m_commands; }          // GET /admin/commands
    bool connected() const { return m_connected; }
    QString problem() const { return m_problem; }                // why not connected ("" when connected or never tried)
    QDateTime updated() const { return m_updated; }

signals:
    void machinesChanged();
    void complianceChanged();
    void fleetChanged();
    void commandsChanged();
    void connectionChanged(bool connected, const QString &problem);

private:
    void fetch(const QString &path, std::function<void(const QJsonObject &)> store);
    void noteStatus(int status, bool networkError);
    void setConnected(bool ok, const QString &problem);

    std::unique_ptr<QNetworkAccessManager> m_ownNam;
    QNetworkAccessManager *m_nam;
    QUrl m_base;
    QByteArray m_token;
    QTimer m_timer;
    QJsonArray m_machines, m_commands;
    QJsonObject m_compliance, m_fleet;
    QDateTime m_updated;
    bool m_connected = false;
    QString m_problem;
};

} // namespace updraft::fleet_client
