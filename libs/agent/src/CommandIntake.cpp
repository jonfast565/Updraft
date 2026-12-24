#include "updraft/agent/CommandIntake.h"

#include "updraft/agent/StoredValues.h"
#include "updraft/base/Crypto.h"

#include <algorithm>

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
    v = fleet::CommandVerifier::verify(envelope, m_trust.trust(), {m_trust.machineHash(), m_config.hostGroups, now, *single, *cosigned});
    if (!v.command) return v;
    fleet::Serials &used = v.command->cosign ? *cosigned : *single;
    used[v.command->account] = v.command->serial;
    if (m_db.setSetting(v.command->cosign ? kCosignedSerials : kSerials, fleet::SerialsJson::of(used).dump())) return v;
    v = {};
    v.error = "its serial could not be recorded, so it could run twice";
    return v;
}

bool CommandIntake::remember(const std::string &envelope, base::TimePoint now)
{
    const std::string hash = base::Crypto::sha256Hex(envelope);
    if (std::any_of(m_refused.begin(), m_refused.end(), [&](const auto &r) { return r.first == hash; })) return false;
    if (m_refused.size() >= kMaxRefusals) {
        // a server sending ever new junk gets silence, not an endless exchange
        if (now - m_refused.front().second < std::chrono::hours(1)) return false;
        m_refused.pop_front();
    }
    m_refused.emplace_back(hash, now);
    return true;
}

std::optional<base::Json> CommandIntake::refusal(const fleet::VerifiedCommand &v, const std::string &envelope, base::TimePoint now)
{
    if (v.command || v.code.empty() || !remember(envelope, now)) return std::nullopt;
    return v.refusal(m_trust.machineHash(), envelope);
}

void CommandIntake::describe(base::Json::Object &fields) const
{
    // unreadable: take() refuses whatever comes back until the setting is repaired
    fields["after"] = fleet::SerialsJson::of(serials(kSerials).value_or(fleet::Serials{}));
    fields["after_cosigned"] = fleet::SerialsJson::of(serials(kCosignedSerials).value_or(fleet::Serials{}));
    if (m_refused.empty()) return;
    base::Json refused = base::Json::Array{};
    for (const auto &[hash, when] : m_refused) refused.push(hash);
    fields["refused"] = std::move(refused);
}

} // namespace updraft::agent
