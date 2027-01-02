#include "updraft/agent_work/PoolKeeper.h"

#include "updraft/base/Fs.h"

#include <algorithm>
#include <vector>

namespace updraft::agent
{

using base::Fs;
using build_pool::BuildVm;
using build_pool::Pool;
using build_pool::PoolRecord;
using Stage = BuildVm::Stage;
using namespace std::chrono_literals;

namespace
{

constexpr std::size_t kLongestRecord = 1 << 20;
constexpr auto kCountsEvery = 1min; // numbers alone are no reason to report more often
constexpr auto kVersionEvery = 6h;

} // namespace

PoolKeeper::PoolKeeper(io::Scheduler& scheduler, Options options, Host host, MakeHost makeHost, MakeRunners makeRunners)
    : m_scheduler(scheduler),
      m_opt(std::move(options)),
      m_host(std::move(host)),
      m_makeHost(std::move(makeHost)),
      m_makeRunners(std::move(makeRunners)),
      m_wishes(m_opt.paused)
{}

PoolKeeper::~PoolKeeper()
{
    *m_alive = false;

    m_thread.stop();
}

bool PoolKeeper::isLeft(const std::string& file)
{
    if (!Fs::existsAny(file))
    {
        return false;
    }

    const auto text = Fs::readFile(file, kLongestRecord);
    const auto record = text ? PoolRecord::fromJson(*text) : std::nullopt;

    return !record || !record->vms.empty();
}

void PoolKeeper::begin()
{
    if (m_opt.pools.empty() && !isLeft(m_opt.file))
    {
        return;
    }

    const auto err = [this]
    {
        work();
    };

    m_thread.start(err);
}

void PoolKeeper::pause(const std::string& pool, bool on)
{
    {
        const std::lock_guard lock(m_lock);

        m_wishes[pool] = on;
    }

    m_thread.wakeUp();
}

void PoolKeeper::say(const std::string& level, const std::string& text)
{
    auto path = [this, alive = m_alive, level, text]
    {
        if (*alive)
        {
            m_host.record(level, text);
        }
    };

    m_scheduler.post(std::move(path));
}

// Something else than before is told at once, numbers every minute.
void PoolKeeper::tell(const State& now)
{
    const auto words = [](const State& s)
    {
        std::vector<std::string> out{ std::to_string(s.runnerDays.value_or(-1)) };

        for (const auto& [name, p] : s.pools)
        {
            out.push_back(name + " " + p.state + " " + p.last + " " + p.at);
        }

        return out;
    };

    const base::TimePoint time = m_opt.now();

    const bool isSoon = time - m_toldAt < kCountsEvery && time >= m_toldAt;
    if (now == m_told || (isSoon && words(now) == words(m_told)))
    {
        return;
    }

    m_told = now;
    m_toldAt = time;

    auto path = [this, alive = m_alive, now]
    {
        if (*alive)
        {
            m_state = now;
            m_host.changed();
        }
    };

    m_scheduler.post(std::move(path));
}

void PoolKeeper::takeWishes(Pool* pool)
{
    std::map<std::string, bool> wishes;

    {
        const std::lock_guard lock(m_lock);

        wishes.swap(m_wishes);
    }

    for (const auto& [name, on] : wishes)
    {
        if (has(name) && !pool->pause(name, on))
        {
            const std::lock_guard lock(m_lock);

            m_wishes.emplace(name, on); // again with the next round
        }
    }
}

PoolKeeper::State PoolKeeper::look(const Pool& pool) const
{
    State out;

    for (const auto& [name, settings] : m_opt.pools)
    {
        fleet::PoolReport& r = out.pools[name];
        const std::string standing = m_opt.hasKey ? pool.standing(name) : "key";
        const bool goesOn = standing.empty() || standing == "enough" || standing == "full" || standing == "later";
        r.state = goesOn ? "on" : standing;
        r.most = settings.atOnce;

        for (const BuildVm& vm : pool.record().vms)
        {
            if (vm.pool == name && !vm.vmOff)
            {
                ++(vm.stage < Stage::Waiting    ? r.starting
                   : vm.stage == Stage::Waiting ? r.waiting
                   : vm.stage == Stage::Working ? r.working
                                                : r.leaving);
            }
        }

        if (const auto it = pool.record().pools.find(name); it != pool.record().pools.end())
        {
            r.done = it->second.done;
            r.failed = it->second.failed;
            r.last = it->second.lastFailure;
            r.at = r.last.empty() ? "" : base::Time::toIso(it->second.failedAt);
        }
    }

    if (m_versionEnds && !m_opt.pools.empty())
    {
        out.runnerDays = int(std::chrono::floor<std::chrono::days>(*m_versionEnds - m_opt.now()).count());
    }

    return out;
}

void PoolKeeper::askVersion(build_pool::RunnerSource& runners)
{
    const base::TimePoint now = m_opt.now();

    if (!m_opt.hasKey || (now - m_versionAsked < kVersionEvery && now >= m_versionAsked))
    {
        return;
    }

    std::optional<base::TimePoint> first;

    for (const auto& [name, pool] : m_opt.pools)
    {
        if (const auto ends = runners.endOfVersion(pool.organization); ends && (!first || *ends < *first))
        {
            first = ends;
        }
    }

    if (first) // else it is asked for again with the next round, which costs nothing before a runner was seen
    {
        m_versionEnds = first;
        m_versionAsked = now;
    }
}

void PoolKeeper::work()
{
    const auto leave = [this]
    {
        return m_thread.stopping().load();
    };

    const auto text =
        Fs::existsAny(m_opt.file) ? Fs::readFile(m_opt.file, kLongestRecord) : std::optional(std::string());
    auto record = !text ? std::nullopt : text->empty() ? std::optional(PoolRecord()) : PoolRecord::fromJson(*text);

    if (!record) // nothing may be made or deleted without knowing what is there
    {
        say("error", "the record of the build VMs can't be read: " + m_opt.file);

        State bad;

        for (const auto& [name, settings] : m_opt.pools)
        {
            bad.pools[name].state = "record";
            bad.pools[name].most = settings.atOnce;
        }

        return tell(bad);
    }

    for (const auto& [name, state] : record->pools)
    {
        if (state.paused && !m_opt.paused.contains(name)) // the agent ended before it was told to go on
        {
            const std::lock_guard lock(m_lock);

            m_wishes.emplace(name, false);
        }
    }

    const auto host = m_makeHost(leave);
    const auto runners = m_makeRunners();
    Pool::Host agent;
    agent.now = m_opt.now;
    agent.leave = leave;

    agent.save = [this](const std::string& json)
    {
        std::string why;
        const bool saved = Fs::writeFileAtomic(m_opt.file, json, Fs::Access::Private, &why);

        if (!saved)
        {
            say("error", "the record of the build VMs can't be written: " + why);
        }

        return saved;
    };

    agent.log = [this](const std::string& level, const std::string& line)
    {
        say(level, line);
    };

    Pool pool(*host, *runners, std::move(agent), std::move(*record));
    do
    {
        takeWishes(&pool);
        pool.round(m_opt.hasKey ? m_opt.pools : Pools());
        askVersion(*runners);
        tell(look(pool));
    } while (m_thread.waitForWake(m_opt.pace));
}

} // namespace updraft::agent
