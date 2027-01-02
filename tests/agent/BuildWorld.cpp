#include "BuildWorld.h"

#include "support/Test.h"

#include <algorithm>

BuildWorld::BuildWorld()
{
    PoolSettings p;
    p.templateName = "build-debian";
    p.network = "builds";
    p.waiting = 1;
    p.atOnce = 3;
    p.organization = "my-org";
    p.labels = { "basement-linux" };

    pools.emplace("linux", p);
    vms["100/own"] = { "files", true };
    foreign.insert("100/own");
    boot();
}

void BuildWorld::boot()
{
    PoolRecord record;

    if (!disk.empty())
    {
        auto read = PoolRecord::fromJson(disk);

        REQUIRE(read);
        record = std::move(*read);
    }

    Pool::Host agent;

    agent.now = [this]
    {
        return clock;
    };

    agent.log = [this](const std::string& level, const std::string& text)
    {
        log.push_back(level + ": " + text);
    };

    agent.save = [this](const std::string& text)
    {
        may();

        if (diskFull)
        {
            return false;
        }

        disk = text;
        may();

        return true;
    };

    pool = std::make_unique<Pool>(*this, *this, std::move(agent), std::move(record));
}

void BuildWorld::may()
{
    if (cutIn > 0 && --cutIn == 0)
    {
        cutIn = -1;
        throw Cut{};
    }
}

void BuildWorld::round(std::chrono::seconds after)
{
    clock += after;

    try
    {
        pool->round(pools);
    }
    catch (const Cut&)
    {
        boot();
    }

    most = std::max(most, builds());
}

void BuildWorld::rounds(int n)
{
    for (int i = 0; i < n; ++i)
    {
        round();
    }
}

int BuildWorld::builds() const
{
    return int(vms.size() - foreign.size());
}

BuildWorld::Vm* BuildWorld::vm(const std::string& name)
{
    for (auto& [id, one] : vms)
    {
        if (one.name == name)
        {
            return &one;
        }
    }

    return nullptr;
}

BuildWorld::Runner* BuildWorld::runner(const std::string& name)
{
    for (auto& [id, one] : runners)
    {
        if (one.name == name)
        {
            return &one;
        }
    }

    return nullptr;
}

std::string BuildWorld::only() const
{
    REQUIRE(pool->record().vms.size() == 1);

    return pool->record().vms.front().name;
}

BuildVm::Stage BuildWorld::stage() const
{
    (void)only();

    return pool->record().vms.front().stage;
}

void BuildWorld::job(const std::string& name)
{
    REQUIRE(runner(name));
    runner(name)->busy = true;
}

void BuildWorld::finish(const std::string& name)
{
    const auto matches = [&](const auto& r)
    {
        return r.second.name == name;
    };

    std::erase_if(runners, matches);

    if (Vm* one = vm(name))
    {
        one->on = false;
    }
}

BuildHost::Found BuildWorld::find(const std::string& name)
{
    may();

    if (hostAway)
    {
        return {};
    }

    for (const auto& [id, one] : vms)
    {
        if (one.name == name)
        {
            return { one.on ? Power::On : Power::Off, id };
        }
    }

    return { Power::Gone, {} };
}

BuildHost::Power BuildWorld::power(const std::string& id)
{
    may();

    if (hostAway)
    {
        return Power::Unknown;
    }

    return !vms.contains(id) ? Power::Gone : vms[id].on ? Power::On : Power::Off;
}

std::string BuildWorld::copy(const std::string& name, const PoolSettings&, std::string* why)
{
    may();

    if (copyFails || hostAway)
    {
        *why = "no";

        return {};
    }

    const std::string next = std::to_string(++number);
    const std::string id = next + "/u" + next;

    vms[id] = { name };
    most = std::max(most, builds());
    may();

    return id;
}

std::string BuildWorld::start(const std::string& id)
{
    may();
    REQUIRE(!foreign.contains(id));

    if (hostAway || !vms.contains(id))
    {
        return "no";
    }

    vms[id].on = true;
    vms[id].upAt = clock + std::chrono::seconds(20);
    may();

    return {};
}

std::string BuildWorld::remove(const std::string& id)
{
    may();
    REQUIRE(!foreign.contains(id)); // never one that isn't its own

    if (hostAway || !vms.contains(id))
    {
        return "no";
    }

    if (const Runner* r = runner(vms[id].name); r && r->busy && vms[id].on)
    {
        deletedBusy.insert(r->name);
    }

    vms.erase(id);
    may();

    return {};
}

bool BuildWorld::answers(const std::string& id)
{
    may();

    return !hostAway && !guestSilent && vms.contains(id) && vms[id].on && clock >= vms[id].upAt;
}

std::string BuildWorld::give(const std::string& id, const std::string& registration)
{
    may();
    REQUIRE(registration == "secret-" + vms[id].name);
    vms[id].registered = true;
    may();

    return {};
}

std::int64_t BuildWorld::freeGib()
{
    may();

    return hostAway ? -1 : free;
}

RunnerSource::Registration BuildWorld::join(const std::string& name, const PoolSettings& p)
{
    may();
    REQUIRE(p.organization == "my-org");
    REQUIRE(!runner(name)); // GitHub would refuse a second one of this name

    if (githubAway || githubRefuses)
    {
        return { githubAway ? Outcome::NotNow : Outcome::Refused, 0, {}, "no" };
    }

    runners[++lastRunner] = { name };
    may();

    return { Outcome::Done, lastRunner, "secret-" + name, {} };
}

RunnerSource::State BuildWorld::state(const std::string& name, std::int64_t, const std::string&)
{
    may();

    if (githubAway)
    {
        return State::Unknown;
    }

    const Runner* r = runner(name);

    return !r ? State::Gone : r->busy ? State::Busy : State::There;
}

RunnerSource::Outcome BuildWorld::remove(const std::string& name, std::int64_t, const std::string&)
{
    may();

    if (beforeRemove)
    {
        beforeRemove();
    }

    if (githubAway)
    {
        return Outcome::NotNow;
    }

    if (const Runner* r = runner(name); r && r->busy)
    {
        return Outcome::Busy;
    }

    const auto matches = [&](const auto& one)
    {
        return one.second.name == name;
    };

    std::erase_if(runners, matches);
    may();

    return Outcome::Done;
}
