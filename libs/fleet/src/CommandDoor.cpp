#include "updraft/fleet/CommandDoor.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandVerifier.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

VerifiedCommand CommandDoor::admit(std::string_view envelope, const Trust& trust, const CommandContext& ctx,
                                   Serials* single, Serials* byTwoPeople, const Save& save)
{
    VerifiedCommand command = CommandVerifier::verify(envelope, trust, ctx);

    if (!command.command && !command.spent)
    {
        return command;
    }

    const Command& otherCommand = command.command ? *command.command : *command.spent;
    Serials& used = otherCommand.needsTwo ? *byTwoPeople : *single;
    const Serials before = used;
    used[otherCommand.account] = otherCommand.serial;

    if (save(otherCommand, command.command.has_value()))
    {
        return command;
    }

    used = before;
    command = {};
    command.error = "its serial could not be recorded, so it could run twice";
    return command;
}

bool CommandDoor::remember(std::string_view envelope, base::TimePoint now)
{
    const std::string hash = base::Crypto::sha256Hex(envelope);

    const auto matches = [&](const auto& r)
    {
        return r.first == hash;
    };

    if (std::any_of(m_refused.begin(), m_refused.end(), matches))
    {
        return false;
    }

    if (m_refused.size() >= kMaxRefusals)
    {
        // a server sending ever new junk gets silence, not an endless exchange
        if (now - m_refused.front().second < std::chrono::hours(1))
        {
            return false;
        }

        m_refused.pop_front();
    }

    m_refused.emplace_back(hash, now);
    return true;
}

std::optional<Json> CommandDoor::refusal(const VerifiedCommand& v, const std::string& machine,
                                         std::string_view envelope, base::TimePoint now)
{
    if (v.command || v.code.empty() || !remember(envelope, now))
    {
        return std::nullopt;
    }

    return v.refusal(machine, envelope);
}

void CommandDoor::describe(Json* report, const Serials& single, const Serials& byTwoPeople) const
{
    report->set("after", SerialsJson::of(single)).set("after_cosigned", SerialsJson::of(byTwoPeople));

    if (m_refused.empty())
    {
        return;
    }

    Json refused = Json::Array{};

    for (const auto& [hash, when] : m_refused)
    {
        refused.push(hash);
    }

    report->set("refused", std::move(refused));
}

} // namespace updraft::fleet
