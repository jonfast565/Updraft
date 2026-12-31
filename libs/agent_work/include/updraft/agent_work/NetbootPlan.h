// +--------------------------------------------------------------------------------------------------+
// | File:        NetbootPlan.h                                                                       |
// | Description: The boot profiles of one netboot command and how far each machine got.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/Netboot.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

// The boot profiles of one netboot command and how far each machine got. Each profile installs once: only the
// installer's own call to its done address marks it done; an unanswered one is never counted as passed.
struct UPDRAFT_AGENT_WORK_EXPORT NetbootPlan
{
    enum class Step
    {
        Waiting,
        Booted,
        Config,
        Done,
        TimedOut
    };
    std::string commandId;
    base::TimePoint expires{};
    fleet::Netboot netboot;
    std::vector<std::string> tokens; // per profile, 32 hex digits: the config and done addresses
    std::vector<Step> steps;         // per profile
    std::int64_t seq = 0;            // the last output number sent
    bool verified = false;           // its files matched their hashes; until then its machines boot locally

    static NetbootPlan make(const std::string& commandId, base::TimePoint expires, const fleet::Netboot& netboot);
    int indexOfMac(std::string_view mac) const;          // -1 when not listed
    int indexOfToken(std::string_view token) const;      // -1 when unknown
    bool installs(int index, base::TimePoint now) const; // verified, not expired, not done yet
    bool bootsInstaller(int index,
                        base::TimePoint now) const; // and its next network boot starts the installer, not its disk
    bool finished() const;                          // every profile is done
    std::vector<std::string> unfinished() const;    // host names
    static std::string stepName(Step s);
    base::Json toJson() const;
    static std::optional<NetbootPlan> fromJson(const base::Json& o);

    static std::optional<NetbootPlan::Step> stepFromName(std::string_view name);
    static bool validToken(std::string_view t);
};

} // namespace updraft::agent
