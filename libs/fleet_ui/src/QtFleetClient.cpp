#include "updraft/fleet_ui/QtFleetClient.h"

#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtTime.h"

#include <QPointer>
#include <QSysInfo>

#include <type_traits>

namespace updraft::fleet_ui
{

QtFleetClient::QtFleetClient(QObject* parent)
    : QObject(parent),
      m_client(m_net.scheduler(), m_net.http())
{
    constexpr int kLookMs = 50;

    const auto lookWhetherSettled = [this]
    {
        if (m_client.settled())
        {
            m_looks.stop();
            m_refreshing.reset();
        }
    };

    m_looks.setInterval(kLookMs);
    connect(&m_looks, &QTimer::timeout, this, lookWhetherSettled);
    m_client.setListener(listener());
}

QtFleetClient::~QtFleetClient() = default;

fleet_client::FleetClient::Listener QtFleetClient::listener()
{
    fleet_client::FleetClient::Listener listener;

    listener.machinesChanged = [this]
    {
        ++m_round;
        m_machines.reset();
        m_rowOf.clear();
        emit machinesChanged();
    };

    listener.complianceChanged = [this]
    {
        m_compliance.reset();
        emit complianceChanged();
    };

    listener.fleetChanged = [this]
    {
        m_fleet.reset();
        emit fleetChanged();
    };

    listener.commandsChanged = [this]
    {
        m_commands.reset();
        emit commandsChanged();
    };

    listener.connectionChanged = [this](bool on, const std::string& problem)
    {
        emit connectionChanged(on, QString::fromStdString(problem));
    };

    listener.liveChanged = [this](bool on)
    {
        emit liveChanged(on);
    };

    listener.sessionEnded = [this](const std::string& why)
    {
        emit sessionEnded(QString::fromStdString(why));
    };

    return listener;
}

QString QtFleetClient::setServer(const QUrl& base, const QByteArray& adminToken)
{
    if (!base.isValid() || base.isRelative())
    {
        return QStringLiteral("The server address must be an https URL.");
    }

    return QString::fromStdString(m_client.setServer(base.toEncoded().toStdString(), adminToken.toStdString()));
}

QString QtFleetClient::setSession(const QUrl& base, const fleet_client::Session& session)
{
    if (!base.isValid() || base.isRelative())
    {
        return QStringLiteral("The server address must be an https URL.");
    }

    return QString::fromStdString(m_client.setSession(base.toEncoded().toStdString(), session));
}

std::unique_ptr<fleet_client::SignIn> QtFleetClient::newSignIn()
{
    return std::make_unique<fleet_client::SignIn>(m_net.scheduler(), m_net.http(),
                                                  "Updraft Fleet on " + QSysInfo::prettyProductName().toStdString());
}

fleet_client::Session QtFleetClient::sessionOf(const QJsonObject& answer)
{
    return fleet_client::Session::read(QtJson::fromQt(answer));
}

void QtFleetClient::request(const QByteArray& method, const QString& path, const QByteArray& body, Callback done)
{
    send(method, path, body, std::move(done), false);
}

// A request that was refused for want of a code did nothing, so it may be sent again; by the same person only.
void QtFleetClient::send(const QByteArray& method, const QString& path, const QByteArray& body, Callback done,
                         bool again)
{
    auto onAnswer =
        [=, this, token = token(), mark = ui_style::Working::instance()->begin()](int status, const base::Json& b)
    {
        const QJsonObject answer = QtJson::toQt(opened(path.toStdString(), status, b)).toObject();

        if (status != 403 || !b["confirm"].asBool() || again || !m_confirm)
        {
            if (done)
            {
                done(status, answer);
            }

            return;
        }

        auto onConfirmed = [=, self = QPointer(this)](bool confirmed)
        {
            if (self && confirmed && self->token() == token)
            {
                return self->send(method, path, body, done, true);
            }

            if (self && done)
            {
                done(status, answer);
            }
        };

        m_confirm(std::move(onConfirmed));
    };

    m_client.request(method.toStdString(), path.toStdString(), body.toStdString(), std::move(onAnswer));
}

void QtFleetClient::poll(const QString& path, Callback done)
{
    auto giveAnswer = [this, path = path.toStdString(), done = std::move(done)](int status, const base::Json& b)
    {
        if (done)
        {
            done(status, QtJson::toQt(opened(path, status, b)).toObject());
        }
    };

    m_client.poll(path.toStdString(), std::move(giveAnswer));
}

void QtFleetClient::get(const std::string& path, fleet_client::FleetClient::Callback done)
{
    auto onAnswerNow = [this, path, done = std::move(done),
                        mark = ui_style::Working::instance()->begin()](int status, const base::Json& b)
    {
        if (done)
        {
            done(status, opened(path, status, b));
        }
    };

    m_client.request("GET", path, {}, std::move(onAnswerNow));
}

// The lists come one by one; each is told only when it changed, so this looks until all have answered.
void QtFleetClient::refresh()
{
    m_client.refresh();

    if (m_client.settled())
    {
        return;
    }

    m_refreshing = ui_style::Working::instance()->begin();
    m_looks.start();
}

quint64 QtFleetClient::watch(const QStringList& topics, std::function<void()> changed)
{
    std::vector<std::string> list;

    for (const QString& one : topics)
    {
        list.push_back(one.toStdString());
    }

    return m_client.watch(std::move(list), std::move(changed));
}

QString QtFleetClient::transport() const
{
    const auto transport = m_client.transport();

    return transport ? QString::fromLatin1(live::Transports::name(*transport)) : QString();
}

template <typename T>
T QtFleetClient::kept(std::optional<T>& in, const base::Json& from) const
{
    if (in)
    {
        return *in;
    }

    ++m_converted;

    if constexpr (std::is_same_v<T, QJsonArray>)
    {
        return in.emplace(QtJson::toQt(from).toArray());
    }
    else
    {
        return in.emplace(QtJson::toQt(from).toObject());
    }
}

QJsonArray QtFleetClient::machines() const
{
    return kept(m_machines, m_client.machines());
}

QJsonObject QtFleetClient::compliance() const
{
    return kept(m_compliance, m_client.compliance());
}

QJsonObject QtFleetClient::fleet() const
{
    return kept(m_fleet, m_client.fleet());
}

QJsonArray QtFleetClient::commands() const
{
    return kept(m_commands, m_client.commands());
}

QJsonObject QtFleetClient::machine(const QString& id) const
{
    const QJsonArray all = machines();

    if (m_rowOf.isEmpty())
    {
        for (int i = int(all.size()) - 1; i >= 0; --i)
        {
            m_rowOf.insert(all[i][u"id"].toString(), i);
        }
    }

    const auto at = m_rowOf.constFind(id);

    return at == m_rowOf.constEnd() ? QJsonObject() : all[*at].toObject();
}

QJsonObject QtFleetClient::commandsAnswer() const
{
    return QtJson::toQt(m_client.commandsAnswer()).toObject();
}

QDateTime QtFleetClient::updated() const
{
    const auto updated = m_client.updated();

    return updated ? QtTime::fromStd(*updated) : QDateTime();
}

} // namespace updraft::fleet_ui
