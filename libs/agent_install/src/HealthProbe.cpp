#include "updraft/agent_install/HealthProbe.h"

#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/base/Process.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <thread>

namespace updraft::agent
{

std::optional<std::string> HealthProbe::command(const std::vector<std::string>& command, int timeoutMs,
                                                const std::atomic<bool>& stop)
{
    base::Process::Options options;
    options.timeoutMs = timeoutMs;
    options.discardOutput = true;

    options.cancelled = [&stop]
    {
        return stop.load();
    };

    const auto result = base::Process::run(command.front(), { command.begin() + 1, command.end() }, options);

    if (result.cancelled)
    {
        return std::nullopt;
    }

    if (result.ok())
    {
        return std::string();
    }

    return !result.started   ? std::string("could not start")
           : result.timedOut ? "did not finish in " + std::to_string(timeoutMs / 1000) + " s"
           : result.crashed  ? std::string("crashed")
                             : "exit " + std::to_string(result.exitCode);
}

std::optional<std::string> HealthProbe::service(const std::string& folder, const AgentConfig::OwnUpdates& limits,
                                                const std::atomic<bool>& stop)
{
    using Clock = std::chrono::steady_clock;
    const auto lasts = std::chrono::milliseconds(limits.confirmMs);
    const auto most = std::chrono::milliseconds(limits.timeoutMs);
    const auto start = Clock::now();
    auto since = start;
    std::vector<std::int64_t> before;

    while (!stop && Clock::now() - start < most)
    {
        const std::vector<std::int64_t> now = OpenPrograms::in(folder);

        const auto ranBefore = [&](std::int64_t pid)
        {
            return std::ranges::find(before, pid) != before.end();
        };

        if (!std::ranges::any_of(now, ranBefore))
        {
            since = Clock::now();
        }
        else if (Clock::now() - since >= lasts)
        {
            return std::string();
        }

        before = now;
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    if (stop)
    {
        return std::nullopt;
    }

    return before.empty() ? "it does not start" : "it does not stay up";
}

} // namespace updraft::agent
