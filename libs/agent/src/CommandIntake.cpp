#include "updraft/agent/CommandIntake.h"

namespace updraft::agent {

namespace {
// {"<account>": the highest serial accepted}, one signature and two
constexpr const char *kSerials = "command.serials", *kCosignedSerials = "command.serials.cosigned";
}

std::optional<fleet::Serials> CommandIntake::serials(const char *setting) const
{
    const auto text = m_db.readSetting(setting);
    if (!text) return std::nullopt;
    if (text->empty()) return fleet::Serials{};
    const auto o = base::Json::parse(*text);
    return o ? fleet::SerialsJson::read(*o) : std::nullopt;
}

bool CommandIntake::readable() const { return serials(kSerials) && serials(kCosignedSerials); }

fleet::VerifiedCommand CommandIntake::take(const std::string &envelope, base::TimePoint now)
{
    auto single = serials(kSerials), cosigned = serials(kCosignedSerials);
    fleet::VerifiedCommand v;
    v.error = "the last command serials in the state database are unreadable";
    if (!single || !cosigned) return v;
    return fleet::CommandDoor::admit(envelope, m_trust.trust(), {m_trust.machineHash(), m_config.hostGroups, now, *single, *cosigned, m_config.automationEnabled}, &*single, &*cosigned, [&](const fleet::Command &c, bool) {
        return m_db.setSetting(c.cosign ? kCosignedSerials : kSerials, fleet::SerialsJson::of(c.cosign ? *cosigned : *single).dump());
    });
}

std::optional<base::Json> CommandIntake::refusal(const fleet::VerifiedCommand &v, const std::string &envelope, base::TimePoint now)
{
    return m_door.refusal(v, m_trust.machineHash(), envelope, now);
}

void CommandIntake::describe(base::Json *report) const
{
    // unreadable: take() refuses whatever comes back until the setting is repaired
    m_door.describe(report, serials(kSerials).value_or(fleet::Serials{}), serials(kCosignedSerials).value_or(fleet::Serials{}));
}

} // namespace updraft::agent
