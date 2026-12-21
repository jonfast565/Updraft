#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtTime.h"

namespace updraft::fleet_ui {

QtFleetClient::QtFleetClient(QObject *parent) : QObject(parent), m_client(m_net.scheduler(), m_net.http())
{
    m_client.setListener(listener());
}

QtFleetClient::~QtFleetClient() = default;

fleet_client::FleetClient::Listener QtFleetClient::listener()
{
    fleet_client::FleetClient::Listener l;
    l.machinesChanged = [this] { emit machinesChanged(); };
    l.complianceChanged = [this] { emit complianceChanged(); };
    l.fleetChanged = [this] { emit fleetChanged(); };
    l.commandsChanged = [this] { emit commandsChanged(); };
    l.connectionChanged = [this](bool on, const std::string &problem) { emit connectionChanged(on, QString::fromStdString(problem)); };
    return l;
}

QString QtFleetClient::setServer(const QUrl &base, const QByteArray &adminToken)
{
    if (!base.isValid() || base.isRelative()) return QStringLiteral("The server address must be an https URL.");
    return QString::fromStdString(m_client.setServer(base.toEncoded().toStdString(), adminToken.toStdString()));
}

void QtFleetClient::request(const QByteArray &method, const QString &path, const QByteArray &body, Callback done)
{
    m_client.request(method.toStdString(), path.toStdString(), body.toStdString(), [done = std::move(done)](int status, const base::Json &b) {
        if (done) done(status, QtJson::toQt(b).toObject());
    });
}

QJsonArray QtFleetClient::machines() const { return QtJson::toQt(m_client.machines()).toArray(); }
QJsonObject QtFleetClient::compliance() const { return QtJson::toQt(m_client.compliance()).toObject(); }
QJsonObject QtFleetClient::fleet() const { return QtJson::toQt(m_client.fleet()).toObject(); }
QJsonArray QtFleetClient::commands() const { return QtJson::toQt(m_client.commands()).toArray(); }
QJsonObject QtFleetClient::commandsAnswer() const { return QtJson::toQt(m_client.commandsAnswer()).toObject(); }

QDateTime QtFleetClient::updated() const
{
    const auto t = m_client.updated();
    return t ? QtTime::fromStd(*t) : QDateTime();
}

} // namespace updraft::fleet_ui
