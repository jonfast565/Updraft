#include "updraft/agent/CommandIntake.h"

#include "updraft/agent/StoredValues.h"
#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::agent {

namespace {
constexpr const char *kSerial = "command.serial";                     // the highest accepted, one signature
constexpr const char *kCosignedSerial = "command.serial.cosigned";    // the highest accepted, two signatures
}

std::optional<std::int64_t> CommandIntake::serial(const char *setting) const { return StoredValues::serial(m_db.setting(setting)); }

bool CommandIntake::readable() const { return serial(kSerial) && serial(kCosignedSerial); }

fleet::VerifiedCommand CommandIntake::take(const std::string &envelope, base::TimePoint now)
{
    const auto single = serial(kSerial), cosigned = serial(kCosignedSerial);
    fleet::VerifiedCommand v;
    v.error = "the last command serial in the state database is unreadable";
    if (!single || !cosigned) return v;
    const fleet::CommandContext ctx{m_machine, m_config.hostGroups, now, *single, *cosigned};
    v = m_config.commandKeys.empty() ? fleet::CommandVerifier::verify(envelope, m_config.publicKey, ctx)
                                     : fleet::CommandVerifier::verify(envelope, m_config.commandKeys, ctx);
    if (!v.command || m_db.setSetting(v.command->cosign ? kCosignedSerial : kSerial, std::to_string(v.command->serial))) return v;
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
    r.set("type", "command_result").set("machine", m_machine).set("outcome", "refused").set("code", v.code).set("final", true);
    // An id is believed only from a payload a listed key vouches for; otherwise the server can match the bytes itself.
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
    fields["after"] = serial(kSerial).value_or(0);
    if (m_config.commandKeys.empty()) return;   // no list to check two signatures against: the server need not send such commands
    fields["after_cosigned"] = serial(kCosignedSerial).value_or(0);
    if (m_refused.empty()) return;
    base::Json refused = base::Json::Array{};
    for (const auto &[hash, when] : m_refused) refused.push(hash);
    fields["refused"] = std::move(refused);
}

} // namespace updraft::agent
