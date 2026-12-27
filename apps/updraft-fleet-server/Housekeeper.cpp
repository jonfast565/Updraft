#include "Housekeeper.h"

using updraft::base::Time;

void Housekeeper::start()
{
    m_thread = std::thread(
        [this]
        {
            run();
        });
}

Housekeeper::~Housekeeper()
{
    if (!m_thread.joinable())
    {
        return;
    }

    {
        std::lock_guard lock(m_lock);
        m_stop = true;
    }

    m_wake.notify_all();
    m_thread.join();
    notes(true);
}

bool Housekeeper::sleep(std::chrono::milliseconds howLong)
{
    std::unique_lock lock(m_lock);
    return !m_wake.wait_for(lock, howLong,
                            [this]
                            {
                                return m_stop;
                            });
}

void Housekeeper::run()
{
    auto next = Clock::now();
    do
    {
        if (Clock::now() < next)
        {
            notes(false);
            continue;
        }

        if (!sweep())
        {
            return;
        }

        next = Clock::now() + kSweepEvery;
    } while (sleep(kTick));
}

bool Housekeeper::sweep()
{
    for (;;)
    {
        bool more = false;

        {
            std::lock_guard lock(m_database);
            more = m_retention.step(Time::now());
        }

        const bool going = sleep(more ? kBetweenBatches : std::chrono::milliseconds(0));

        if (!more || !going)
        {
            noteSweep(); // also when the server stops halfway: what is gone is gone
        }

        if (!going)
        {
            return false;
        }

        if (!more)
        {
            return true;
        }
    }
}

// Sweeps that found nothing to do are not worth an entry.
void Housekeeper::noteSweep()
{
    std::lock_guard lock(m_database);
    const Retention::Counts& c = m_retention.counts();

    const bool overCapNews = c.overCapBytes > 0 && m_overCap == 0;
    if (c.any() || !m_retention.error().empty() || overCapNews)
    {
        m_audit.swept(c.toJson(), m_retention.error(), Time::now());
    }

    m_overCap = c.overCapBytes;
}

void Housekeeper::notes(bool closing)
{
    std::string why;
    const std::int64_t dropped = m_export ? m_export->takeDropped(&why) : 0;
    std::lock_guard lock(m_database);

    if (m_everyTick && !closing)
    {
        m_everyTick();
    }

    m_audit.flush(Time::now(), closing);

    if (dropped > 0)
    {
        m_audit.exportFailed(dropped, why, Time::now());
    }
}
