#include "updraft/machine_care/AccountKeeper.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::agent
{

AccountKeeper::AccountKeeper(io::Scheduler& scheduler, Host host, Make make)
    : m_scheduler(scheduler),
      m_host(std::move(host)),
      m_make(std::move(make))
{}

AccountKeeper::~AccountKeeper()
{
    *m_alive = false;

    m_cancel = true;

    if (m_worker.joinable())
    {
        m_worker.join();
    }
}

void AccountKeeper::abandon(const std::string& saved, const std::function<void(const std::string&)>& interrupted)
{
    for (const std::string& id : base::Text::split(saved, ','))
    {
        if (!id.empty())
        {
            interrupted(id);
        }
    }
}

std::string AccountKeeper::add(const std::string& id, const fleet::AccountChange& c)
{
    auto carryOut = [c](AccountSystem& system)
    {
        return AccountSystem::carryOut(system, c);
    };

    return add(Job
    {
        id,
        {},
        std::move(carryOut),
        {}
    });
}

std::string AccountKeeper::add(Job job)
{
    const auto matches = [](const Job& j)
    {
        return !j.id.empty();
    };

    if (!job.id.empty() && std::ranges::count_if(m_waiting, matches) >= std::ptrdiff_t(kMostWaiting))
    {
        return "too-many";
    }

    m_waiting.push_back(std::move(job));
    remember();
    next();
    return {};
}

void AccountKeeper::run(std::function<Then()> onThread)
{
    if (m_worker.joinable())
    {
        m_worker.join(); // the last one has already posted its answer
    }

    auto work = [this, alive = m_alive, onThread = std::move(onThread)]
    {
        auto path = [alive, then = onThread()]
        {
            if (*alive)
            {
                then();
            }
        };

        m_scheduler.post(std::move(path));
    };

    m_worker = std::thread(std::move(work));
}

void AccountKeeper::next()
{
    if (m_running || m_waiting.empty())
    {
        return;
    }

    m_running = true;

    if (!m_waiting.front().before)
    {
        return work();
    }

    const auto readAccounts = [this]
    {
        const auto isCancelled = [this]
        {
            return m_cancel.load();
        };

        const AccountReport now = m_make(isCancelled)->read();

        return [this, now]
        {
            if (const auto over = m_waiting.front().before(now))
            {
                finish(*over, now);
            }
            else
            {
                work();
            }
        };
    };

    run(readAccounts);
}

void AccountKeeper::work()
{
    const bool looks = bool(m_waiting.front().done);

    auto now = [this, looks, work = m_waiting.front().work]
    {
        const auto isCancelledNow = [this]
        {
            return m_cancel.load();
        };

        const auto system = m_make(isCancelledNow);
        const Outcome outcome = work(*system);
        const AccountReport after = looks ? system->read() : AccountReport();

        return [this, outcome, after]
        {
            finish(outcome, after);
        };
    };

    run(std::move(now));
}

void AccountKeeper::finish(const Outcome& o, const AccountReport& after)
{
    const Job job = std::move(m_waiting.front());

    m_waiting.pop_front();
    m_running = false;
    remember();

    if (job.done)
    {
        job.done(o, after);
    }

    if (!job.id.empty())
    {
        m_host.result(job.id, o);
    }

    next();
}

void AccountKeeper::remember() const
{
    std::string ids;

    for (const Job& j : m_waiting)
    {
        if (!j.id.empty())
        {
            ids += (ids.empty() ? "" : ",") + j.id;
        }
    }

    m_host.save(ids);
}

} // namespace updraft::agent
