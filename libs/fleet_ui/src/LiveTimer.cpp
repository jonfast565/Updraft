#include "updraft/fleet_ui/LiveTimer.h"

#include <algorithm>

namespace updraft::fleet_ui {

LiveTimer::LiveTimer(QtFleetClient *client, QObject *parent) : QObject(parent), m_client(client)
{
    m_timer.setSingleShot(true);
    m_soon.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &LiveTimer::tick);
    connect(&m_soon, &QTimer::timeout, this, [this] { --m_owed; tick(); });
    connect(client, &QtFleetClient::liveChanged, this, [this] { if (m_on) arm(); });
}

LiveTimer::~LiveTimer() { setTopics({}); }

void LiveTimer::setTopics(const QStringList &topics)
{
    if (topics == m_topics) return;
    m_topics = topics;
    m_owed = 0;
    if (!m_client) return;
    if (m_watch) m_client->unwatch(m_watch);
    m_watch = topics.isEmpty() ? 0 : m_client->watch(topics, [this] { hint(); });
}

void LiveTimer::start()
{
    m_on = true;
    if (!m_last.isValid()) m_last.start();
    arm();
}

void LiveTimer::stop()
{
    m_on = false;
    m_owed = 0;
    m_timer.stop();
    m_soon.stop();
}

void LiveTimer::hint()
{
    m_owed = 2;
    if (m_on) arm();
}

void LiveTimer::arm()
{
    m_timer.start(m_client && m_client->live() ? std::max(m_interval, kSafetyNetMs) : m_interval);
    if (m_owed <= 0) return m_soon.stop();
    const int apart = m_owed > 1 ? kApartMs : kSecondMs;
    m_soon.start(int(std::max<qint64>(0, apart - m_last.elapsed())));
}

void LiveTimer::tick()
{
    m_last.start();
    if (m_single) {
        m_on = false;
        m_timer.stop();
        m_soon.stop();
    } else {
        arm();
    }
    emit timeout();
}

} // namespace updraft::fleet_ui
