#pragma once
#include "updraft/fleet_client/FleetClient.h"
#include "updraft/fleet_ui/Export.h"
#include "updraft/io/QtNetwork.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QUrl>
#include <functional>

namespace updraft::fleet_ui {

// The fleet client for the console's widgets: fleet_client::FleetClient on Qt's network, with its listener turned
// into signals and its JSON into QJson. Lives on the GUI thread.
class UPDRAFT_FLEET_UI_EXPORT QtFleetClient : public QObject {
    Q_OBJECT
public:
    using Callback = std::function<void(int status, const QJsonObject &body)>;

    explicit QtFleetClient(QObject *parent = nullptr);
    ~QtFleetClient() override;

    // https, or http to localhost (tests, local servers). Returns an empty string when accepted, else why not.
    QString setServer(const QUrl &base, const QByteArray &adminToken);
    bool configured() const { return m_client.configured(); }
    QUrl server() const { return QUrl(QString::fromStdString(m_client.server())); }

    void startPolling(int intervalMs = 15000) { m_client.startPolling(std::chrono::milliseconds(intervalMs)); }
    void stopPolling() { m_client.stopPolling(); }
    void refresh() { m_client.refresh(); }
    void request(const QByteArray &method, const QString &path, const QByteArray &body, Callback done);

    QJsonArray machines() const;      // GET /admin/machines
    QJsonObject compliance() const;   // GET /admin/compliance
    QJsonObject fleet() const;        // GET /admin/fleet (per product versions, failures, rollouts)
    QJsonArray commands() const;      // GET /admin/commands
    QJsonObject commandsAnswer() const;   // ...with what else it says ("kept_days")
    bool connected() const { return m_client.connected(); }
    QString problem() const { return QString::fromStdString(m_client.problem()); }   // "" when connected or never tried
    QDateTime updated() const;

signals:
    void machinesChanged();
    void complianceChanged();
    void fleetChanged();
    void commandsChanged();
    void connectionChanged(bool connected, const QString &problem);

private:
    fleet_client::FleetClient::Listener listener();

    io::QtNetwork m_net;   // before the client, which sends on it
    fleet_client::FleetClient m_client;
};

} // namespace updraft::fleet_ui
