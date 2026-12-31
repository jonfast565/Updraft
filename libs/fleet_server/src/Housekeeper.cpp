#include "Housekeeper.h"

using updraft::base::Time;

void Housekeeper::start()
{
    const auto work = [this]
    {
        run();
    };

    m_thread.start(work);
}

Housekeeper::~Housekeeper()
{
    if (!m_thread.started())
    {
        return;
    }

    m_thread.stop();
    notes(true);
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
    } while (m_thread.sleepFor(kTick));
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

        const bool going = m_thread.sleepFor(more ? kBetweenBatches : std::chrono::milliseconds(0));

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
    const Retention::Counts& counts = m_retention.counts();

    const bool overCapNews = counts.overCapBytes > 0 && m_overCap == 0;
    if (counts.any() || !m_retention.error().empty() || overCapNews)
    {
        m_audit.swept(counts.toJson(), m_retention.error(), Time::now());
    }

    m_overCap = counts.overCapBytes;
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
