#include "Bench.h"

#include "HostSide.h"
#include "RunnerSide.h"
#include "support/Wait.h"
#include "updraft/agent_work/PoolKeeper.h"

using namespace std::chrono_literals;

void Bench::start()
{
    keeper.reset();

    agent::PoolKeeper::Options o;
    o.pools = world.pools;
    o.file = file();
    o.hasKey = hasKey;
    o.paused = paused;
    o.pace = 1ms;

    o.now = [this] // only the keeper's thread asks
    {
        return world.clock += 1s;
    };

    const auto record = [this](const std::string& level, const std::string& text)
    {
        said.push_back(level + ": " + text);
    };

    const auto makeHost = [this](const std::function<bool()>&)
    {
        return std::make_unique<HostSide>(&world);
    };

    const auto makeRunners = [this]
    {
        return std::make_unique<RunnerSide>(&world);
    };

    const auto l1 = [this]
    {
        ++changes;
    };

    keeper = std::make_unique<agent::PoolKeeper>(posts, std::move(o), agent::PoolKeeper::Host
    {
        l1,
        record
    }, makeHost,
                                                 makeRunners);
    keeper->begin();
}

bool Bench::until(const std::function<bool(const fleet::PoolReport&)>& done)
{
    const auto look = [&]
    {
        posts.run();

        const auto& all = keeper->state().pools;

        return all.contains("linux") && done(all.at("linux"));
    };

    return ::updraft::test::Wait::until(look, 20000);
}
