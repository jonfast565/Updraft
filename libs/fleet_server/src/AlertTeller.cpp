#include "AlertTeller.h"

#include "updraft/base/LocalTime.h"
#include "updraft/fleet/AuditEntry.h"

#include <algorithm>

void AlertTeller::takeResults(TimePoint now)
{
    std::vector<Result> results;

    {
        std::lock_guard lock(m_resultLock);

        results.swap(m_results);
    }

    for (const Result& done : results)
    {
        Receiver& receiver = m_receivers[done.receiver];
        const bool news = done.why.empty() != receiver.trouble.empty();
        receiver.busy = false;
        receiver.trouble = done.why;
        receiver.failures = done.why.empty() ? 0 : receiver.failures + 1;

        if (done.why.empty())
        {
            m_store.told(receiver.name, receiver.sent);
        }

        receiver.next =
            now +
            (done.why.empty() ? kBetween : std::chrono::minutes(std::min(60, 1 << std::min(6, receiver.failures - 1))));

        if (receiver.failures == 1)
        {
            m_audit.changed("alerts-not-sent", receiver.name,
                            Json().set("reason", updraft::fleet::AuditEntry::clean(done.why, 200)), now);
        }

        if (news)
        {
            m_changed();
        }
    }
}

void AlertTeller::tell(int which, TimePoint now)
{
    Receiver& receiver = m_receivers[which];

    const bool on = which == 0 ? m_settings.mail.on : m_settings.webhook.on;
    if (!on && !receiver.busy)
    {
        return m_store.pass(receiver.name);
    }

    if (receiver.busy || now < receiver.next)
    {
        return;
    }

    std::vector<Alert> news = m_store.untold(receiver.name);
    std::vector<Alert> quiet;
    const auto hushed = m_words.silenced(now);

    const auto matches = [&](const Alert& a)
    {
        if (!hushed.contains(a.machine))
        {
            return false;
        }

        if (!a.ended.empty())
        {
            quiet.push_back(a); // over before anybody was told: nobody will be
        }

        return true;
    };

    std::erase_if(news, matches);

    if (!quiet.empty())
    {
        m_store.told(receiver.name, quiet);
    }

    if (news.empty() || m_settings.quietAt(updraft::base::LocalTime::fromUtc(now).minuteOfDay()))
    {
        return;
    }

    const auto open = m_store.open();

    const auto isRaised = [](const Alert& a)
    {
        return !a.raised.empty();
    };

    const AlertMessage message(m_words.lines(news), std::size_t(std::ranges::count_if(open, isRaised)));
    AlertSender::Job job;
    job.to = m_settings;
    job.webhook = which == 1;

    if (job.webhook)
    {
        job.body = message.body(now);
    }
    else
    {
        job.mail = message.mail(m_settings, now);
    }

    job.done = [this, which](const std::string& why)
    {
        std::lock_guard lock(m_resultLock);

        m_results.push_back({ which, why });
    };

    if (!m_sender->send(std::move(job)))
    {
        return; // next time
    }

    receiver.busy = true;
    receiver.sent = std::move(news);
}

void AlertTeller::startOver()
{
    for (Receiver& one : m_receivers)
    {
        one.next = {};
        one.trouble.clear();
        one.failures = 0;
    }
}

bool AlertTeller::stuck() const
{
    return !m_receivers[0].trouble.empty() || !m_receivers[1].trouble.empty();
}

void AlertTeller::addTrouble(Json* out) const
{
    for (const Receiver& r : m_receivers)
    {
        if (!r.trouble.empty())
        {
            out->set(std::string(r.name) + "_trouble", r.trouble);
        }
    }
}
