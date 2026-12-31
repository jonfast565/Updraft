#include "updraft/agent_work/NetbootPlan.h"

#include "StepName.h"
#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::agent
{

using base::Json;
using fleet::BootProfile;

namespace
{

const StepName kSteps[] =
{
    {
        NetbootPlan::Step::Waiting,
        "waiting"
    },
    {
        NetbootPlan::Step::Booted,
        "booted"
    },
    {
        NetbootPlan::Step::Config,
        "config"
    },
    {
        NetbootPlan::Step::Done,
        "done"
    },
    {
        NetbootPlan::Step::TimedOut,
        "timeout"
    }
};

}

std::optional<NetbootPlan::Step> NetbootPlan::stepFromName(std::string_view name)
{
    for (const auto& e : kSteps)
    {
        if (name == e.name)
        {
            return e.s;
        }
    }

    return std::nullopt;
}

bool NetbootPlan::validToken(std::string_view t)
{
    const auto matches = [](char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
    };

    return t.size() == 32 && std::ranges::all_of(t, matches);
}

NetbootPlan NetbootPlan::make(const std::string& commandId, base::TimePoint expires, const fleet::Netboot& netboot)
{
    NetbootPlan plan;
    plan.commandId = commandId;
    plan.expires = expires;
    plan.netboot = netboot;

    for (std::size_t i = 0; i < netboot.profiles.size(); ++i)
    {
        plan.tokens.push_back(base::Crypto::toHex(base::Crypto::randomBytes(16)));
        plan.steps.push_back(Step::Waiting);
    }

    return plan;
}

int NetbootPlan::indexOfMac(std::string_view mac) const
{
    for (std::size_t i = 0; i < netboot.profiles.size(); ++i)
    {
        if (netboot.profiles[i].mac == mac)
        {
            return int(i);
        }
    }

    return -1;
}

int NetbootPlan::indexOfToken(std::string_view token) const
{
    if (!validToken(token))
    {
        return -1;
    }

    for (std::size_t i = 0; i < tokens.size(); ++i)
    {
        if (tokens[i] == token)
        {
            return int(i);
        }
    }

    return -1;
}

bool NetbootPlan::installs(int index, base::TimePoint now) const
{
    if (index < 0 || std::size_t(index) >= steps.size() || !verified || now >= expires)
    {
        return false;
    }

    return steps[std::size_t(index)] != Step::Done && steps[std::size_t(index)] != Step::TimedOut;
}

// Windows and Proxmox restart from their own disk before they are done.
bool NetbootPlan::bootsInstaller(int index, base::TimePoint now) const
{
    if (!installs(index, now))
    {
        return false;
    }

    const BootProfile& profile = netboot.profiles[std::size_t(index)];

    return !(profile.windows() || profile.proxmox()) || int(steps[std::size_t(index)]) < int(Step::Config);
}

bool NetbootPlan::finished() const
{
    const auto matches = [](Step s)
    {
        return s == Step::Done;
    };

    return std::ranges::all_of(steps, matches);
}

std::vector<std::string> NetbootPlan::unfinished() const
{
    std::vector<std::string> out;

    for (std::size_t i = 0; i < steps.size(); ++i)
    {
        if (steps[i] != Step::Done)
        {
            out.push_back(netboot.profiles[i].hostname);
        }
    }

    return out;
}

std::string NetbootPlan::stepName(Step s)
{
    for (const auto& e : kSteps)
    {
        if (e.s == s)
        {
            return e.name;
        }
    }

    return {};
}

Json NetbootPlan::toJson() const
{
    Json steps_ = Json::Array{};
    Json tokens_ = Json::Array{};

    for (const Step s : steps)
    {
        steps_.push(stepName(s));
    }

    for (const std::string& t : tokens)
    {
        tokens_.push(t);
    }

    Json json;

    return json.set("command", commandId)
        .set("expires", base::Time::toIso(expires))
        .set("profiles", fleet::Netboot::toJson(netboot))
        .set("tokens", std::move(tokens_))
        .set("steps", std::move(steps_))
        .set("seq", seq);
}

// The plan as saved by this agent; anything that does not read back is dropped rather than half-used.
std::optional<NetbootPlan> NetbootPlan::fromJson(const Json& o)
{
    NetbootPlan plan;
    const auto expires = base::Time::parseIso(o["expires"].asString());

    if (!o.isObject() || !expires || !fleet::Netboot::read(o["profiles"], &plan.netboot, nullptr))
    {
        return std::nullopt;
    }

    plan.commandId = o["command"].asString();
    plan.expires = *expires;
    plan.seq = o["seq"].integer().value_or(0);

    const Json& tokens = o["tokens"];
    const Json& steps = o["steps"];
    const std::size_t n = plan.netboot.profiles.size();

    if (plan.commandId.empty() || !tokens.isArray() || !steps.isArray() || tokens.size() != n || steps.size() != n)
    {
        return std::nullopt;
    }

    for (std::size_t i = 0; i < n; ++i)
    {
        const auto step = stepFromName(steps.array()[i].asString());
        const std::string token = tokens.array()[i].asString();

        if (!step || !validToken(token))
        {
            return std::nullopt;
        }

        plan.tokens.push_back(token);
        plan.steps.push_back(*step);
    }

    return plan;
}

} // namespace updraft::agent
