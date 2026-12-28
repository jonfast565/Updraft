#include "updraft/fleet/CommandDraft.h"

#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandCodec.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

// Only what the console can send once more from what it holds: the rest has forms and windows of its own.
std::string CommandDraft::problem(const Command& c)
{
    if (!CommandBuilder::repeatable(c.action))
    {
        return "a draft can't be for '" + CommandCodec::actionName(c.action) + "': a person does that in the console";
    }

    const auto matches = [](const VmEntry& e)
    {
        return e.op == VmEntry::Op::Delete || Vms::needsConfirmation(e.op);
    };

    if (std::any_of(c.vms.vms.begin(), c.vms.vms.end(), matches))
    {
        return "that deletes data for good: a person does it in the console";
    }

    if (c.action == CommandAction::RunScript && c.overrideWindow)
    {
        return "a script has no maintenance window to override"; // and the console would not pass it on
    }

    return c.sealedScript.empty() ? std::string() : "the script of a draft has to be readable";
}

std::optional<Command> CommandDraft::read(const Json& wanted, const std::string& id, int validMinutes,
                                          base::TimePoint now, std::string* why)
{
    static const std::vector<std::string> known
    {
        "action", "product", "version", "override_window", "accept_license", "script", "schedule", "message", "fetch",
        "packages", "vms", "all", "machines", "host_groups"
    };

    const auto refuse = [why](std::string text)
    {
        *why = std::move(text);

        return std::nullopt;
    };

    if (!wanted.isObject())
    {
        return refuse("a command is an object");
    }

    for (const auto& [name, value] : wanted.object())
    {
        if (std::find(known.begin(), known.end(), name) == known.end())
        {
            return refuse("a draft has no '" + name.substr(0, 60) + "'");
        }
    }

    if (validMinutes < 1 || validMinutes > kMostMinutes)
    {
        return refuse("a command is valid for 1 minute to 30 days");
    }

    Json json = wanted;

    json.set("v", 1)
        .set("id", id)
        .set("account", kNobody)
        .set("serial", 1)
        .set("issued", base::Time::toIso(now))
        .set("expires", base::Time::toIso(now + std::chrono::minutes(validMinutes)));

    auto decoded = CommandCodec::decode(json.dump(), why);

    if (!decoded)
    {
        return std::nullopt;
    }

    if (std::string bad = problem(*decoded); !bad.empty())
    {
        return refuse(std::move(bad));
    }

    return decoded;
}

std::optional<Command> CommandDraft::open(std::string_view payload, std::string* why)
{
    auto decoded = CommandCodec::decode(payload, why);

    if (!decoded)
    {
        return std::nullopt;
    }

    std::string bad = problem(*decoded);

    if (bad.empty() && (decoded->account != kNobody || decoded->needsTwo))
    {
        bad = "that is no draft";
    }

    if (bad.empty() && CommandCodec::encode(*decoded) != payload)
    {
        bad = "it holds something this version can't show"; // nobody signs what they can't see
    }

    if (bad.empty())
    {
        return decoded;
    }

    *why = std::move(bad);

    return std::nullopt;
}

} // namespace updraft::fleet
