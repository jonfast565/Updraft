#include "updraft/fleet_forms/LiveTimer.h"

#include "updraft/ui_style/Working.h"

#include <algorithm>

namespace updraft::fleet_ui
{

LiveTimer::LiveTimer(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{
    m_timer.setSingleShot(true);
    m_soon.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &LiveTimer::tick);

    const auto onTimeout = [this]
    {
        --m_owed;
        tick();
    };

    connect(&m_soon, &QTimer::timeout, this, onTimeout);

    const auto onLiveChanged = [this]
    {
        if (m_on)
        {
            arm();
        }
    };

    connect(client, &QtFleetClient::liveChanged, this, onLiveChanged);
}

LiveTimer::~LiveTimer()
{
    setTopics({});
}

void LiveTimer::setTopics(const QStringList& topics)
{
    if (topics == m_topics)
    {
        return;
    }

    m_topics = topics;
    m_owed = 0;

    if (!m_client)
    {
        return;
    }

    if (m_watch)
    {
        m_client->unwatch(m_watch);
    }

    const auto events = [this]
    {
        hint();
    };

    m_watch = topics.isEmpty() ? 0 : m_client->watch(topics, events);
}

void LiveTimer::start()
{
    m_on = true;

    if (!m_last.isValid())
    {
        m_last.start();
    }

    arm();
}

void LiveTimer::stop()
{
    m_on = false;
    m_owed = 0;
    m_asked.invalidate();
    m_timer.stop();
    m_soon.stop();
}

void LiveTimer::asked()
{
    m_asked.start();
}

void LiveTimer::answered()
{
    if (!m_asked.isValid())
    {
        return;
    }

    m_took = m_asked.elapsed();
    m_asked.invalidate();

    if (m_on && m_owed > 0)
    {
        arm();
    }
}

void LiveTimer::hint()
{
    m_owed = 2;

    if (m_on)
    {
        arm();
    }
}

void LiveTimer::arm()
{
    m_timer.start(m_client && m_client->live() ? std::max(m_interval, kSafetyNetMs) : m_interval);

    if (m_owed <= 0 || m_asked.isValid())
    {
        return m_soon.stop();
    }

    const qint64 apart =
        std::max<qint64>(m_owed > 1 ? kApartMs : kSecondMs,
                         std::min<qint64>(20 * m_took, kMostMs)); // a twentieth of the time at most, as FleetClient

    m_soon.start(int(std::max<qint64>(0, apart - m_last.elapsed())));
}

void LiveTimer::tick()
{
    m_last.start();

    if (m_single)
    {
        m_on = false;
        m_timer.stop();
        m_soon.stop();
    }
    else
    {
        arm();
    }

    const ui_style::Working::Quiet quiet;

    emit timeout();
}

} // namespace updraft::fleet_ui
