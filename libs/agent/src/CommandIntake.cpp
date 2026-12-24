#include "updraft/agent/CommandIntake.h"

#include "updraft/agent/StoredValues.h"
#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::agent {

namespace {
// {"<account>": the highest serial accepted}, one signature and two
constexpr const char *kSerials = "command.serials", *kCosignedSerials = "command.serials.cosigned";

base::Json jsonOf(const fleet::Serials &serials)
{
    base::Json o{base::Json::Object{}};
    for (const auto &[account, serial] : serials) o.set(account, serial);
    return o;
}
}

std::optional<fleet::Serials> CommandIntake::serials(const char *setting) const
{
    const auto text = m_db.readSetting(setting);
    if (!text) return std::nullopt;
    fleet::Serials out;
    if (text->empty()) return out;
    const auto o = base::Json::parse(*text);
    if (!o || !o->isObject()) return std::nullopt;
    for (const auto &[account, serial] : o->object()) {
        if (!serial.integer() || *serial.integer() < 1) return std::nullopt;
        out[account] = *serial.integer();
    }
    return out;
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
    if (m_db.setSetting(v.command->cosign ? kCosignedSerials : kSerials, jsonOf(used).dump())) return v;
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
    base::Json r;
    r.set("type", "command_result").set("machine", m_trust.machineHash()).set("outcome", "refused").set("code", v.code).set("final", true);
    // An id is believed only from a payload an account vouches for; otherwise the server can match the bytes itself.
    const auto env = fleet::CommandEnvelope::parse(envelope);
    if (!v.refusedId.empty()) r.set("command", v.refusedId);
    else if (env) r.set("payload_sha256", base::Crypto::sha256Hex(env->payload));
    base::Json keys = base::Json::Array{};
    for (const fleet::Signer &s : v.refusedKeys) keys.push(s.fingerprint);
    if (keys.size() > 0) r.set("signers", std::move(keys));
    return r;
}

void CommandIntake::describe(base::Json::Object &fields) const
{
    // unreadable: take() refuses whatever comes back until the setting is repaired
    fields["after"] = jsonOf(serials(kSerials).value_or(fleet::Serials{}));
    fields["after_cosigned"] = jsonOf(serials(kCosignedSerials).value_or(fleet::Serials{}));
    if (m_refused.empty()) return;
    base::Json refused = base::Json::Array{};
    for (const auto &[hash, when] : m_refused) refused.push(hash);
    fields["refused"] = std::move(refused);
}

} // namespace updraft::agent
