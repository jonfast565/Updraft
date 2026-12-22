#include "updraft/fleet_ui/QtFleetClient.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtTime.h"

#include <QSysInfo>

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
    l.liveChanged = [this](bool on) { emit liveChanged(on); };
    l.sessionEnded = [this](const std::string &why) { emit sessionEnded(QString::fromStdString(why)); };
    return l;
}

QString QtFleetClient::setServer(const QUrl &base, const QByteArray &adminToken)
{
    if (!base.isValid() || base.isRelative()) return QStringLiteral("The server address must be an https URL.");
    return QString::fromStdString(m_client.setServer(base.toEncoded().toStdString(), adminToken.toStdString()));
}

QString QtFleetClient::setSession(const QUrl &base, const fleet_client::Session &session)
{
    if (!base.isValid() || base.isRelative()) return QStringLiteral("The server address must be an https URL.");
    return QString::fromStdString(m_client.setSession(base.toEncoded().toStdString(), session));
}

std::unique_ptr<fleet_client::SignIn> QtFleetClient::newSignIn()
{
    return std::make_unique<fleet_client::SignIn>(m_net.scheduler(), m_net.http(), "Updraft Fleet on " + QSysInfo::prettyProductName().toStdString());
}

fleet_client::Session QtFleetClient::sessionOf(const QJsonObject &answer) { return fleet_client::Session::read(QtJson::fromQt(answer)); }

void QtFleetClient::request(const QByteArray &method, const QString &path, const QByteArray &body, Callback done)
{
    m_client.request(method.toStdString(), path.toStdString(), body.toStdString(), [this, path = path.toStdString(), done = std::move(done)](int status, const base::Json &b) {
        if (done) done(status, QtJson::toQt(opened(path, status, b)).toObject());
    });
}

void QtFleetClient::poll(const QString &path, Callback done)
{
    m_client.poll(path.toStdString(), [this, path = path.toStdString(), done = std::move(done)](int status, const base::Json &b) { if (done) done(status, QtJson::toQt(opened(path, status, b)).toObject()); });
}

void QtFleetClient::get(const std::string &path, fleet_client::FleetClient::Callback done)
{
    m_client.request("GET", path, {}, [this, path, done = std::move(done)](int status, const base::Json &b) { if (done) done(status, opened(path, status, b)); });
}

quint64 QtFleetClient::watch(const QStringList &topics, std::function<void()> changed)
{
    std::vector<std::string> t;
    for (const QString &one : topics) t.push_back(one.toStdString());
    return m_client.watch(std::move(t), std::move(changed));
}

QString QtFleetClient::transport() const
{
    const auto t = m_client.transport();
    return t ? QString::fromLatin1(live::Transports::name(*t)) : QString();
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
