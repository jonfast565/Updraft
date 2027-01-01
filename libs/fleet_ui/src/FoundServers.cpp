#include "updraft/fleet_ui/FoundServers.h"

#include "updraft/fleet_setup/OwnServer.h"
#include "updraft/keys/KnownFleet.h"

#include <utility>

namespace updraft::fleet_ui
{

using fleet_find::FleetFinder;

FoundServers::Make FoundServers::s_make;

FoundServers::FoundServers(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_finder(s_make ? s_make() : nullptr)
{
    m_silent.setSingleShot(true);

    const auto onSilent = [this]
    {
        m_silent.start(kLaterMs);
        seek(m_client->server());
    };

    connect(&m_silent, &QTimer::timeout, this, onSilent);
    connect(client, &QtFleetClient::connectionChanged, this, &FoundServers::onConnection);
}

void FoundServers::setMake(Make make)
{
    s_make = std::move(make);
}

void FoundServers::useSystem()
{
    const auto make = []
    {
        auto finder = std::make_shared<FleetFinder>(FleetFinder::systemFile(), keys::KnownFleet::shared());

        finder->restore();
        return finder;
    };

    fleet_setup::OwnServer::goDirect(fleet_setup::OwnServer::usualFolder());
    setMake(make);
}

void FoundServers::onConnection(bool ok)
{
    if (!m_finder || !m_client->configured())
    {
        return;
    }

    if (ok)
    {
        m_silent.stop();
        m_finder->worked(m_client->server().toEncoded().toStdString());
    }
    else if (!m_silent.isActive())
    {
        m_silent.start(kSoonMs);
    }
}

void FoundServers::look()
{
    if (!m_finder || m_looking)
    {
        return;
    }

    m_looking = true;
    emit changed();

    const auto job = [this, finder = m_finder](const std::atomic<bool>& cancelled) -> BackgroundJob::Finish
    {
        const auto stop = [&cancelled]
        {
            return cancelled.load();
        };

        auto found = finder->look(stop);

        return [this, found = std::move(found)]() mutable
        {
            m_looking = false;
            m_all = std::move(found);
            emit changed();
        };
    };

    m_look.start(job);
}

void FoundServers::stop()
{
    m_look.cancel();
    m_looking = false;
}

void FoundServers::seek(const QUrl& server)
{
    if (!m_finder || m_seeking || server.isEmpty())
    {
        return;
    }

    m_seeking = true;

    const auto job = [this, finder = m_finder, server](const std::atomic<bool>& cancelled) -> BackgroundJob::Finish
    {
        const auto stop = [&cancelled]
        {
            return cancelled.load();
        };

        const bool found = finder->seek(server.toEncoded().toStdString(), stop);

        return [this, server, found]
        {
            m_seeking = false;

            if (found)
            {
                emit moved(server);
            }
        };
    };

    m_seek.start(job);
}

} // namespace updraft::fleet_ui
