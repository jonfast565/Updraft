#include "updraft/agent/CommandIntake.h"

#include "updraft/agent_config/AgentConfig.h"

namespace updraft::agent
{

namespace
{

// {"<account>": the highest serial accepted}, one signature and two
constexpr const char* kSerials = "command.serials";
constexpr const char* kSerialsOfTwo = "command.serials.cosigned";

}

std::optional<fleet::Serials> CommandIntake::serials(const char* setting) const
{
    const auto text = m_db.readSetting(setting);

    if (!text)
    {
        return std::nullopt;
    }

    if (text->empty())
    {
        return fleet::Serials{};
    }

    const auto parsed = base::Json::parse(*text);

    return parsed ? fleet::SerialsJson::read(*parsed) : std::nullopt;
}

bool CommandIntake::readable() const
{
    return serials(kSerials) && serials(kSerialsOfTwo);
}

fleet::VerifiedCommand CommandIntake::take(const std::string& envelope, base::TimePoint now)
{
    auto single = serials(kSerials);
    auto byTwoPeople = serials(kSerialsOfTwo);
    fleet::VerifiedCommand command;
    command.error = "the last command serials in the state database are unreadable";

    if (!single || !byTwoPeople)
    {
        return command;
    }

    const auto save = [&](const fleet::Command& c, bool)
    {
        return m_db.setSetting(c.needsTwo ? kSerialsOfTwo : kSerials,
                               fleet::SerialsJson::of(c.needsTwo ? *byTwoPeople : *single).dump());
    };

    return fleet::CommandDoor::admit(
        envelope, m_trust.trust(),
        { m_trust.machineHash(), m_config.hostGroups, now, *single, *byTwoPeople, m_config.automationEnabled },
        &*single, &*byTwoPeople, save);
}

std::optional<base::Json> CommandIntake::refusal(const fleet::VerifiedCommand& v, const std::string& envelope,
                                                 base::TimePoint now)
{
    return m_door.refusal(v, m_trust.machineHash(), envelope, now);
}

void CommandIntake::describe(base::Json* report) const
{
    // unreadable: take() refuses whatever comes back until the setting is repaired
    m_door.describe(report, serials(kSerials).value_or(fleet::Serials{}),
                    serials(kSerialsOfTwo).value_or(fleet::Serials{}));
}

} // namespace updraft::agent
